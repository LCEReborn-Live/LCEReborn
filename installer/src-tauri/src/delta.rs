//! Reader for the LCEUPD1 format produced by tools/partial_update.py.
//! Only first-time installation may use a Portable archive.
use super::{
    archive, maintenance, owned_file,
    release::{self, Download, Package, Release, METADATA_LIMIT},
    Entry, Job, Outcome, Progress, Receipt,
};
use anyhow::{bail, ensure, Context, Result};
use base64::{engine::general_purpose::STANDARD, Engine};
use flate2::{Decompress, FlushDecompress, Status};
use serde::Deserialize;
use sha2::{Digest, Sha256};
use std::{
    collections::BTreeMap,
    fs::{self, File},
    io::{Read, Seek, Write},
    path::Path,
};

const LOCAL: &str = "lce-install.json";
const CHUNK: usize = 1024 * 1024;
const LIMIT: u64 = 16 * 1024 * 1024 * 1024;

#[derive(Deserialize)]
struct Identity {
    schema: u32,
    platform: String,
    architecture: String,
    version: String,
}
fn platform(pkg: Package) -> Result<(&'static str, &'static str, &'static str)> {
    Ok(match pkg {
        Package::Win => ("windows", "x64", "LCE-Windows"),
        Package::Linux => ("linux", "x64", "LCE-Linux-x64"),
        Package::LinuxArm => ("linux", "arm64", "LCE-Linux-arm64"),
        Package::Mac | Package::MacArm => bail!("No macOS patch format is published yet."),
    })
}
impl Identity {
    fn check(&self, pkg: Package, version: &str) -> Result<()> {
        let (os, arch, _) = platform(pkg)?;
        ensure!(
            self.schema == 1
                && self.platform == os
                && self.architecture == arch
                && self.version == version,
            "Update manifest does not match this platform or release."
        );
        Ok(())
    }
}
#[derive(Deserialize, PartialEq, Eq)]
struct Fingerprint {
    bytes: u64,
    sha256: String,
    executable: Option<bool>,
}
#[derive(Deserialize)]
struct Inventory {
    #[serde(flatten)]
    id: Identity,
    build: String,
    files: BTreeMap<String, Fingerprint>,
}
#[derive(Deserialize)]
struct Catalog {
    #[serde(flatten)]
    id: Identity,
    target: String,
    packages: Vec<Patch>,
}
#[derive(Deserialize)]
struct Patch {
    from: String,
    from_version: String,
    name: String,
    bytes: u64,
    sha256: String,
    add: Vec<String>,
    replace: Vec<String>,
    remove: Vec<String>,
}
#[derive(Deserialize)]
struct Header {
    base: String,
    target: String,
    write: Vec<String>,
    remove: Vec<String>,
}
fn sha(data: &[u8]) -> String {
    format!("{:x}", Sha256::digest(data))
}
fn digest(s: &str) -> bool {
    s.len() == 64 && s.bytes().all(|c| c.is_ascii_hexdigit())
}
fn inventory(raw: &[u8], pkg: Package, tag: &str) -> Result<Inventory> {
    ensure!(
        !raw.is_empty() && raw.len() <= METADATA_LIMIT,
        "Invalid inventory size."
    );
    let inv: Inventory = serde_json::from_slice(raw).context("Invalid game inventory")?;
    inv.id.check(pkg, tag)?;
    ensure!(
        !inv.build.is_empty() && inv.files.len() < 150_000,
        "Invalid game build."
    );
    let mut seen = BTreeMap::new();
    let mut remaining = LIMIT;
    for (name, f) in &inv.files {
        archive::relative(name)?;
        let first = name.split('/').next().unwrap().to_lowercase();
        ensure!(
            !matches!(
                first.as_str(),
                LOCAL
                    | "saves"
                    | "worlds"
                    | "profiles"
                    | "logs"
                    | "crash-reports"
                    | "screenshots"
                    | "shaderpacks"
                    | "mods"
                    | "launcher_profiles.json"
                    | "launcher.ini"
                    | "launcher-instance.lock"
            ) && !first.starts_with("unins")
                && !first.starts_with(".lce-"),
            "Reserved path in patch: {name}"
        );
        for end in name
            .match_indices('/')
            .map(|(i, _)| i)
            .chain(std::iter::once(name.len()))
        {
            let prefix = &name[..end];
            let value = seen.entry(prefix.to_lowercase()).or_insert(prefix);
            ensure!(
                *value == prefix && (end == name.len() || !inv.files.contains_key(prefix)),
                "Conflicting game paths."
            );
        }
        ensure!(
            digest(&f.sha256)
                && f.bytes <= remaining
                && f.executable.is_some() == (pkg != Package::Win),
            "Invalid fingerprint for {name}"
        );
        remaining -= f.bytes;
    }
    let required: &[&str] = if pkg == Package::Win {
        &[
            "LCERebornLauncher.exe",
            "LCEReborn.exe",
            "LCERebornUpdateHelper.exe",
            "Qt6Core.dll",
        ]
    } else {
        &["LCERebornLauncher", "LCEReborn"]
    };
    for &name in required {
        ensure!(
            inv.files
                .get(name)
                .is_some_and(|f| f.bytes > 0 && f.executable.unwrap_or(true)),
            "Missing required program {name}"
        );
    }
    Ok(inv)
}

// The manifest tag uses version-prefixed filenames. Older releases attach
// the same two JSON files directly to the game tag.
fn manifests(
    shared: Option<&Release>,
    target: &Release,
    prefix: &str,
) -> Result<(Download, Download)> {
    for (source, stem) in shared
        .into_iter()
        .map(|r| (r, format!("{}--{prefix}", target.tag_name)))
        .chain(std::iter::once((target, prefix.to_owned())))
    {
        if let Some(updates) = source.asset(&format!("{stem}-Updates.json"))? {
            let install = source
                .asset(&format!("{stem}-Install.json"))?
                .context("Incomplete patch catalog. Retry after publication.")?;
            return Ok((updates, install));
        }
    }
    bail!(
        "No patch catalog is published for {} on this platform. Your files are unchanged.",
        target.tag_name
    )
}
fn select<'a>(
    catalog: &'a Catalog,
    base: &str,
    current: &str,
    release: &Release,
    pkg: Package,
    install: &Download,
    shared: Option<&Release>,
) -> Result<(&'a Patch, Download)> {
    catalog.id.check(pkg, &release.tag_name)?;
    ensure!(
        digest(base) && digest(&catalog.target) && catalog.target == install.hash,
        "The catalog and inventory disagree."
    );
    let patch = catalog
        .packages
        .iter()
        .find(|p| p.from == base && p.from_version == current)
        .with_context(|| {
            format!(
                "No direct patch from {current} to {}. Your installation is unchanged.",
                release.tag_name
            )
        })?;
    let expected = format!(
        "{}-{}-{}.lcepatch",
        platform(pkg)?.2,
        &base[..16],
        &catalog.target[..16]
    );
    ensure!(patch.name == expected, "Unexpected patch filename.");
    let asset = shared.map(|r| r.asset(&expected)).transpose()?.flatten()
        .or(release.asset(&expected)?)
        .context("The patch is not published yet.")?;
    ensure!(
        asset.size == patch.bytes && asset.hash == patch.sha256,
        "Patch metadata mismatch."
    );
    Ok((patch, asset))
}
fn validate_diff(old: &Inventory, new: &Inventory, p: &Patch) -> Result<()> {
    let mut add = Vec::new();
    let mut replace = Vec::new();
    let mut remove = Vec::new();
    for (key, data) in &new.files {
        match old.files.get(key) {
            None => add.push(key),
            Some(before) if before != data => replace.push(key),
            _ => (),
        }
    }
    for key in old.files.keys() {
        if !new.files.contains_key(key) {
            remove.push(key);
        }
    }
    ensure!(
        p.add.iter().eq(add) && p.replace.iter().eq(replace) && p.remove.iter().eq(remove),
        "Patch operations do not match the inventories."
    );
    Ok(())
}
fn count(reader: &mut impl Read) -> Result<usize> {
    let mut n = [0; 4];
    reader.read_exact(&mut n)?;
    Ok(u32::from_be_bytes(n) as usize)
}
fn unpack(
    reader: &mut impl Read,
    dir: &Path,
    p: &Patch,
    new: &Inventory,
    raw: &[u8],
    job: &Job,
    progress: &mut Progress<'_>,
) -> Result<Vec<Entry>> {
    let mut magic = [0; 8];
    reader.read_exact(&mut magic)?;
    ensure!(&magic == b"LCEUPD1\n", "Unsupported patch format.");
    let n = count(reader)?;
    ensure!(
        (1..=METADATA_LIMIT).contains(&n),
        "Invalid patch header size."
    );
    let mut bytes = vec![0; n];
    reader.read_exact(&mut bytes)?;
    let header: Header = serde_json::from_slice(&bytes)?;
    ensure!(
        header.base == p.from
            && STANDARD.decode(&header.target)? == raw
            && header.write.iter().eq(p.add.iter().chain(&p.replace))
            && header.remove == p.remove,
        "Patch header does not match its catalog."
    );
    let total: u64 = header.write.iter().map(|name| new.files[name].bytes).sum();
    let mut done = 0u64;
    let mut input = vec![0; CHUNK + 65536];
    let mut output = vec![0; CHUNK + 1];
    for name in &header.write {
        job.check()?;
        let f = &new.files[name];
        let path = dir.join(archive::relative(name)?);
        fs::create_dir_all(path.parent().unwrap())?;
        let mut file = File::create_new(path)?;
        let mut hash = Sha256::new();
        let mut remaining = f.bytes;
        while remaining > 0 {
            job.check()?;
            let len = count(reader)?;
            ensure!(
                len > 0 && len <= input.len(),
                "Invalid compressed block size."
            );
            reader.read_exact(&mut input[..len])?;
            let expected = remaining.min(CHUNK as u64);
            let mut dec = Decompress::new(true);
            let status = dec.decompress(&input[..len], &mut output, FlushDecompress::Finish)?;
            ensure!(
                status == Status::StreamEnd
                    && dec.total_in() == len as u64
                    && dec.total_out() == expected,
                "Invalid block in {name}"
            );
            file.write_all(&output[..expected as usize])?;
            hash.update(&output[..expected as usize]);
            remaining -= expected;
            done += expected;
            progress.send(
                "Extracting changed files",
                69 + (done * 27 / total.max(1)) as u8,
                done,
                total,
            );
        }
        ensure!(
            format!("{:x}", hash.finalize()) == f.sha256,
            "Checksum mismatch for {name}"
        );
        archive::set_exec(&file, f.executable.unwrap_or(false))?;
    }
    ensure!(
        reader.read(&mut [0])? == 0,
        "Unexpected data at the end of the patch."
    );
    fs::write(dir.join(LOCAL), raw)?;
    let mut files: Vec<_> = new
        .files
        .iter()
        .map(|(path, f)| Entry {
            path: path.clone(),
            digest: f.sha256.clone(),
            size: f.bytes,
            executable: f.executable.unwrap_or(false),
        })
        .collect();
    files.push(Entry {
        path: LOCAL.into(),
        size: raw.len() as u64,
        digest: sha(raw),
        executable: false,
    });
    Ok(files)
}

#[cfg(test)]
pub(super) fn update(
    receipt: &Path,
    old: Receipt,
    pkg: Package,
    job: &Job,
    progress: &mut Progress<'_>,
) -> Result<Option<Outcome>> {
    let nightly = old.version.contains("-nightly.");
    update_channel(receipt, old, pkg, nightly, job, progress)
}

pub(super) fn update_channel(
    receipt: &Path,
    mut old: Receipt,
    pkg: Package,
    nightly: bool,
    job: &Job,
    progress: &mut Progress<'_>,
) -> Result<Option<Outcome>> {
    progress.send("Checking for updates", 0, 0, 0);
    let target = release::target(job, nightly)?;
    let switching = nightly != old.version.contains("-nightly.");
    if !switching && !release::newer(&target.tag_name, &old.version)? {
        return Ok(None);
    }
    let shared = release::manifest_release(job)?;
    let (updates, install) = manifests(shared.as_ref(), &target, platform(pkg)?.2)?;
    progress.send("Reading patch catalog", 0, 0, 0);
    let catalog: Catalog = serde_json::from_slice(&release::metadata(&updates, job)?)?;
    let local = match old
        .files
        .iter()
        .find(|e| e.path == LOCAL)
    {
        Some(local) => local,
        None => {
            let full = target.portable(pkg)?;
            bail!("FULL_PACKAGE_CONFIRM:{}", serde_json::json!({
                "tag": full.tag, "bytes": full.size,
            }));
        }
    };
    ensure!(
        local.size <= METADATA_LIMIT as u64,
        "Installation inventory is too large."
    );
    let path = owned_file(&old.root, local)?
        .context("The installation inventory has changed. No files were modified.")?;
    let data = fs::read(path)?;
    ensure!(
        sha(&data) == local.digest,
        "The installed inventory has changed."
    );
    let base = inventory(&data, pkg, &old.version)?;
    catalog.id.check(pkg, &target.tag_name)?;
    ensure!(catalog.target == install.hash, "Catalog target mismatch");
    let target_hash = install.hash.clone();
    let mut nodes = vec![(target, catalog, install)];
    let mut history = release::history(job, false)?;
    history.extend(release::history(job, true)?);
    for candidate in history {
        if candidate.tag_name == nodes[0].0.tag_name
            || !release::newer(&candidate.tag_name, &old.version)?
            || release::newer(&candidate.tag_name, &nodes[0].0.tag_name)? {
            continue;
        }
        let stem = format!("{}--{}", candidate.tag_name, platform(pkg)?.2);
        let shared_catalog = match shared.as_ref() {
            Some(shared) => shared.asset(&format!("{stem}-Updates.json"))?.is_some(),
            None => false,
        };
        if !shared_catalog && candidate.asset(&format!("{}-Updates.json", platform(pkg)?.2))?.is_none() {
            continue;
        }
        let (updates, install) = manifests(shared.as_ref(), &candidate, platform(pkg)?.2)?;
        let catalog: Catalog = serde_json::from_slice(&release::metadata(&updates, job)?)?;
        catalog.id.check(pkg, &candidate.tag_name)?;
        ensure!(catalog.target == install.hash, "Catalog target mismatch");
        nodes.push((candidate, catalog, install));
    }
    let mut graph = Vec::new();
    for (release, catalog, install) in &nodes {
        let mut edges = Vec::new();
        for patch in &catalog.packages {
            if !release::newer(&release.tag_name, &patch.from_version).unwrap_or(false) {
                continue;
            }
            // Include only edges backed by matching published payload metadata.
            select(catalog, &patch.from, &patch.from_version, release, pkg, install, shared.as_ref())?;
            edges.push(crate::update_path::Patch {
                from: patch.from.clone(), from_version: patch.from_version.clone(),
                name: patch.name.clone(), bytes: patch.bytes, sha256: patch.sha256.clone(),
                add: patch.add.clone(), replace: patch.replace.clone(), remove: patch.remove.clone(),
            });
        }
        graph.push(crate::update_path::Catalog {
            schema: 1, platform: catalog.id.platform.clone(), architecture: catalog.id.architecture.clone(),
            version: catalog.id.version.clone(), target: catalog.target.clone(), packages: edges,
        });
    }
    let route = match crate::update_path::smallest(&graph, &local.digest, &target_hash) {
        Ok(route) => route,
        Err(error) => {
            if !error.to_string().starts_with("No incremental update path is available.") {
                return Err(error);
            }
            let full = nodes[0].0.portable(pkg)?;
            bail!("FULL_PACKAGE_CONFIRM:{}", serde_json::json!({
                "tag": full.tag, "bytes": full.size,
            }));
        }
    };
    let base_hash = local.digest.clone();
    // Setup 0.2 receipts predate the executable flag. Restore it only from
    // the exact inventory whose digest was recorded at installation.
    ensure!(
        old.files.len() == base.files.len() + 1,
        "Installation inventory mismatch."
    );
    let total = old.files.len() as u64;
    for (i, entry) in old.files.iter_mut().enumerate() {
        job.check()?;
        if entry.path == LOCAL {
            continue;
        }
        let f = base
            .files
            .get(&entry.path)
            .context("Unexpected file in setup record.")?;
        ensure!(
            f.bytes == entry.size && f.sha256 == entry.digest,
            "Installation record mismatch."
        );
        entry.executable = f.executable.unwrap_or(false);
        progress.send("Checking installed files", 0, i as u64, total);
        ensure!(
            owned_file(&old.root, entry)?.is_some(),
            "A game file was changed or is missing. Restore it and retry.\n{}",
            entry.path
        );
    }
    let stage = tempfile::Builder::new()
        .prefix(".lce-patch-")
        .tempdir_in(old.root.parent().context("Missing installation parent")?)?;
    let dir = stage.path().join("payload");
    fs::create_dir(&dir)?;
    let mut current = base;
    let mut current_hash = base_hash;
    let mut current_version = old.version.clone();
    let mut files = Vec::new();
    for (ci, pi) in route {
        let (release, catalog, install) = &nodes[ci];
        let edge = &graph[ci].packages[pi];
        ensure!(edge.from_version == current_version, "Patch chain version mismatch");
        let (patch, asset) = select(catalog, &current_hash, &current_version, release, pkg, install, shared.as_ref())?;
        let raw = release::metadata(install, job)?;
        let new = inventory(&raw, pkg, &release.tag_name)?;
        validate_diff(&current, &new, patch)?;
        let step = tempfile::tempdir_in(stage.path())?;
        let mut file = tempfile::tempfile_in(step.path())?;
        release::download(&asset, &mut file, job, progress)?;
        file.rewind()?;
        files = unpack(&mut file, step.path(), patch, &new, &raw, job, progress)
            .context("Could not verify the patch chain")?;
        for name in patch.remove.iter().chain(patch.replace.iter()).chain(patch.add.iter())
            .map(String::as_str).chain(std::iter::once(LOCAL)) {
            let destination = dir.join(archive::relative(name)?);
            if destination.is_file() { fs::remove_file(&destination)?; }
            let source = step.path().join(name);
            if source.is_file() {
                fs::create_dir_all(destination.parent().context("Missing patch parent")?)?;
                fs::rename(source, destination)?;
            }
        }
        current_hash = install.hash.clone();
        current_version = release.tag_name.clone();
        current = new;
    }
    job.check()?;
    maintenance::apply(
        receipt,
        old,
        stage.path(),
        files,
        current_version,
        job,
        progress,
    )
    .map(Some)
}

// Legacy installs carry the same inventory as portable distributions. Adoption
// records only files authenticated by the published inventory; user files never
// become installer-owned merely because they are present in the directory.
pub(super) fn legacy(root: &Path, pkg: Package, job: Option<&Job>) -> Result<Option<Receipt>> {
    let path = root.join(LOCAL);
    let metadata = match fs::symlink_metadata(&path) {
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => return Ok(None),
        value => value?,
    };
    super::valid_root(root)?;
    ensure!(!super::link(&metadata) && metadata.is_file()
        && metadata.len() <= METADATA_LIMIT as u64, "Invalid legacy inventory");
    let raw = fs::read(&path)?;
    let id: Identity = serde_json::from_slice(&raw)?;
    let inv = inventory(&raw, pkg, &id.version)?;
    if let Some(job) = job {
        let shared = release::manifest_release(job)?.context("Published inventories unavailable")?;
        let name = format!("{}--{}-Install.json", id.version, platform(pkg)?.2);
        let published = shared.asset(&name)?.context("Legacy version has no published inventory")?;
        ensure!(published.hash == sha(&raw) && published.size == raw.len() as u64,
            "Legacy inventory does not match published release");
    }
    let mut files: Vec<_> = inv.files.into_iter().map(|(path, fp)| Entry {
        path, digest: fp.sha256, size: fp.bytes, executable: fp.executable.unwrap_or(false),
    }).collect();
    files.push(Entry { path: LOCAL.into(), digest: sha(&raw), size: raw.len() as u64, executable: false });
    let record = Receipt { schema: 1, root: root.to_owned(), version: id.version, files, shortcut: None };
    if let Some(job) = job {
        for entry in &record.files {
            job.check()?;
            ensure!(owned_file(root, entry)?.is_some(),
                "Legacy game file changed or missing: {}. User files were not modified.", entry.path);
        }
    }
    Ok(Some(record))
}

#[cfg(test)]
mod tests;
