//! Minimum-byte routes through the existing release catalog graph.
use anyhow::{ensure, Context, Result};
use serde::Deserialize;
use std::collections::{BTreeMap, BTreeSet};

#[derive(Clone, Debug, Deserialize)]
pub struct Patch {
    pub from: String,
    pub from_version: String,
    pub name: String,
    pub bytes: u64,
    pub sha256: String,
    pub add: Vec<String>,
    pub replace: Vec<String>,
    pub remove: Vec<String>,
}

#[derive(Debug, Deserialize)]
pub struct Catalog {
    pub schema: u32,
    pub platform: String,
    pub architecture: String,
    pub version: String,
    pub target: String,
    pub packages: Vec<Patch>,
}

pub fn hash(value: &str) -> bool {
    value.len() == 64 && value.bytes().all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b))
}

/// Return catalog/package indices. There is deliberately no full-package edge.
pub fn smallest(catalogs: &[Catalog], source: &str, target: &str) -> Result<Vec<(usize, usize)>> {
    ensure!(hash(source) && hash(target), "Invalid manifest digest");
    let mut distance = BTreeMap::from([(source.to_owned(), 0u64)]);
    let mut previous = BTreeMap::new();
    let mut settled = BTreeSet::new();
    loop {
        let next = distance.iter().filter(|(node, _)| !settled.contains(*node))
            .min_by_key(|(_, bytes)| *bytes).map(|(node, bytes)| (node.clone(), *bytes));
        let Some((node, cost)) = next else { break };
        if node == target { break; }
        settled.insert(node.clone());
        for (ci, catalog) in catalogs.iter().enumerate() {
            ensure!(catalog.schema == 1 && hash(&catalog.target), "Invalid update catalog");
            for (pi, patch) in catalog.packages.iter().enumerate() {
                ensure!(hash(&patch.from) && hash(&patch.sha256) && patch.bytes > 0,
                    "Invalid patch fingerprint");
                if patch.from != node { continue; }
                let candidate = cost.checked_add(patch.bytes).context("Update size overflow")?;
                if distance.get(&catalog.target).is_none_or(|old| candidate < *old) {
                    distance.insert(catalog.target.clone(), candidate);
                    previous.insert(catalog.target.clone(), (node.clone(), ci, pi));
                }
            }
        }
    }
    ensure!(distance.contains_key(target),
        "No incremental update path is available. No full game archive was downloaded.");
    let mut result = Vec::new();
    let mut node = target;
    while node != source {
        let (parent, ci, pi) = previous.get(node).context("Incomplete update path")?;
        result.push((*ci, *pi));
        node = parent;
    }
    result.reverse();
    Ok(result)
}

#[cfg(test)]
mod tests {
    use super::*;
    fn digest(n: u8) -> String { format!("{n:064x}") }
    fn catalog(target: u8, edges: &[(u8, u64)]) -> Catalog {
        Catalog { schema: 1, platform: "windows".into(), architecture: "x64".into(),
            version: format!("v1.0.{target}"), target: digest(target),
            packages: edges.iter().map(|(from, bytes)| Patch {
                from: digest(*from), from_version: format!("v1.0.{from}"),
                name: "patch.lcepatch".into(), bytes: *bytes, sha256: digest(99),
                add: vec![], replace: vec![], remove: vec![],
            }).collect() }
    }
    #[test]
    fn chain_beats_direct_download() {
        let graph = [catalog(2, &[(1, 20)]), catalog(3, &[(1, 100), (2, 30)])];
        assert_eq!(smallest(&graph, &digest(1), &digest(3)).unwrap(), [(0, 0), (1, 1)]);
    }
    #[test]
    fn direct_beats_chain() {
        let graph = [catalog(2, &[(1, 20)]), catalog(3, &[(1, 10), (2, 30)])];
        assert_eq!(smallest(&graph, &digest(1), &digest(3)).unwrap(), [(1, 0)]);
    }
    #[test]
    fn unavailable_route_is_explicit_error() {
        assert!(smallest(&[catalog(3, &[(2, 30)])], &digest(1), &digest(3)).is_err());
    }
    #[test]
    fn cycles_terminate_and_current_version_needs_no_download() {
        let graph = [catalog(2, &[(1, 20)]), catalog(1, &[(2, 30)])];
        assert!(smallest(&graph, &digest(1), &digest(3)).is_err());
        assert!(smallest(&graph, &digest(1), &digest(1)).unwrap().is_empty());
    }
}
