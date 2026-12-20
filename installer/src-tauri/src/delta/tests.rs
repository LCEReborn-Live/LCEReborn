use super::*;
use flate2::{write::ZlibEncoder, Compression};
use serde_json::{json, Value};
use tempfile::tempdir;

fn fingerprint(data: &[u8], executable: bool) -> Value {
    json!({"bytes":data.len(),"sha256":sha(data),"executable":executable})
}
fn example(tag: &str, game: &[u8]) -> Value {
    json!({"schema":1,"platform":"linux","architecture":"x64","version":tag,"build":"test",
        "files":{"LCERebornLauncher":fingerprint(b"unchanged",true),"LCEReborn":fingerprint(game,true)}})
}
fn make_release(tag: &str, names: &[&str]) -> Release {
    let assets: Vec<_> = names.iter().map(|name|json!({
        "name":name, "size":8, "digest":format!("sha256:{}",sha(name.as_bytes())),
        "browser_download_url":format!("https://github.com/LCEReborn-Live/LCEReborn/releases/download/{tag}/{name}")
    })).collect();
    serde_json::from_value(json!({"tag_name":tag,"draft":false,"prerelease":false,"assets":assets}))
        .unwrap()
}

#[test]
fn legacy_detection_does_not_claim_personal_files_or_write_receipts() -> Result<()> {
    let temp = tempdir()?;
    let root = temp.path().join("LCEReborn Live");
    fs::create_dir(&root)?;
    fs::create_dir(root.join("saves"))?;
    fs::write(root.join("saves/world.dat"), b"personal world")?;
    let raw = serde_json::to_vec(&example("v1.0.0", b"game"))?;
    fs::write(root.join(LOCAL), &raw)?;
    let record = legacy(&root, Package::Linux, None)?.unwrap();
    assert_eq!(record.version, "v1.0.0");
    assert_eq!(record.files.len(), 3);
    assert!(!record.files.iter().any(|entry| entry.path.starts_with("saves")));
    assert_eq!(fs::read(root.join("saves/world.dat"))?, b"personal world");
    assert_eq!(fs::read(root.join(LOCAL))?, raw);
    assert!(legacy(&root, Package::Win, None).is_err());
    Ok(())
}

#[test]
fn manifest_tag_has_priority_and_never_selects_a_portable_archive() -> Result<()> {
    let inline = make_release(
        "v2.0.0",
        &["LCE-Windows-Updates.json", "LCE-Windows-Install.json"],
    );
    let shared = make_release(
        "update-manifests",
        &[
            "v2.0.0--LCE-Windows-Updates.json",
            "v2.0.0--LCE-Windows-Install.json",
        ],
    );
    let (updates, install) = manifests(Some(&shared), &inline, "LCE-Windows")?;
    assert_eq!(updates.tag, "update-manifests");
    assert_eq!(install.tag, updates.tag);
    assert_eq!(manifests(None, &inline, "LCE-Windows")?.0.tag, "v2.0.0");
    let unrelated = make_release("update-manifests", &[]);
    assert_eq!(manifests(Some(&unrelated), &inline, "LCE-Windows")?.0.tag, "v2.0.0");
    let later = make_release("v2.0.1", &["LCEReborn-Live-Portable-2.0.1.zip"]);
    assert!(manifests(Some(&shared), &later, "LCE-Windows").is_err());
    let partial = make_release("update-manifests", &["v2.0.0--LCE-Windows-Updates.json"]);
    assert!(manifests(Some(&partial), &inline, "LCE-Windows").is_err());
    Ok(())
}

#[test]
fn patch_requires_matching_base_version_platform_and_digest() -> Result<()> {
    let base = sha(b"old");
    let target = sha(b"LCE-Linux-x64-Install.json");
    let name = format!("LCE-Linux-x64-{}-{}.lcepatch", &base[..16], &target[..16]);
    let release = make_release("v2.0.0", &[&name, "LCE-Linux-x64-Install.json"]);
    let install = release.asset("LCE-Linux-x64-Install.json")?.unwrap();
    let mut catalog: Catalog = serde_json::from_value(json!({
        "schema":1,"platform":"linux","architecture":"x64","version":"v2.0.0",
        "target":target,"packages":[{"name":name,"from":base,"from_version":"v1.0.0",
        "bytes":8,"sha256":sha(name.as_bytes()),"add":[],"replace":[],"remove":[]}]
    }))?;
    let get = |c: &Catalog, hash: &str, v: &str, pkg| {
        select(c, hash, v, &release, pkg, &install, None).map(|(_, d)| d)
    };
    assert!(get(&catalog, &base, "v1.0.0", Package::Linux)?
        .url
        .ends_with(&name));
    assert!(get(&catalog, &sha(b"other"), "v1.0.0", Package::Linux).is_err());
    assert!(get(&catalog, &base, "v1.1.0", Package::Linux).is_err());
    assert!(get(&catalog, &base, "v1.0.0", Package::LinuxArm).is_err());
    let shared = make_release("update-manifests", &[&name]);
    let empty = make_release("v2.0.0", &[]);
    let (_, archived) = select(&catalog, &base, "v1.0.0", &empty,
        Package::Linux, &install, Some(&shared))?;
    assert_eq!(archived.tag, "update-manifests");
    let (_, preferred) = select(&catalog, &base, "v1.0.0", &release,
        Package::Linux, &install, Some(&shared))?;
    assert_eq!(preferred.tag, "update-manifests");
    catalog.packages[0].sha256 = sha(b"corrupt");
    assert!(select(&catalog, &base, "v1.0.0", &empty,
        Package::Linux, &install, Some(&shared)).is_err());
    assert!(get(&catalog, &base, "v1.0.0", Package::Linux).is_err());
    Ok(())
}

#[test]
fn rejects_user_data_and_ambiguous_names() -> Result<()> {
    for path in [
        "../other",
        "Saves/test",
        "mods/x",
        "lce-install.json",
        "lcereborn",
        "LCEReborn/bin",
    ] {
        let mut doc = example("v2.0.0", b"new");
        doc["files"][path] = fingerprint(b"", false);
        assert!(
            inventory(&serde_json::to_vec(&doc)?, Package::Linux, "v2.0.0").is_err(),
            "{path}"
        );
    }
    Ok(())
}

fn block(out: &mut Vec<u8>, bytes: &[u8]) {
    out.extend_from_slice(&(bytes.len() as u32).to_be_bytes());
    out.extend_from_slice(bytes);
}
#[test]
fn multiblock_update_stages_only_changed_files_and_rejects_corruption() -> Result<()> {
    let data = vec![19; CHUNK + 37];
    let mut before = example("v1.0.0", b"old");
    before["files"]["old"] = fingerprint(b"removed", false);
    let mut after = example("v2.0.0", &data);
    after["files"]["sub/empty"] = fingerprint(b"", false);
    let base = serde_json::to_vec(&before)?;
    let raw = serde_json::to_vec(&after)?;
    let old = inventory(&base, Package::Linux, "v1.0.0")?;
    let new = inventory(&raw, Package::Linux, "v2.0.0")?;
    let mut patch: Patch = serde_json::from_value(
        json!({"from":sha(&base),"from_version":"v1.0.0",
        "name":"test.lcepatch","bytes":1,"sha256":"","add":["sub/empty"],"replace":["LCEReborn"],"remove":[]}),
    )?;
    assert!(validate_diff(&old, &new, &patch).is_err());
    patch.remove.push("old".into());
    validate_diff(&old, &new, &patch)?;
    let header = json!({"base":sha(&base),"target":STANDARD.encode(&raw),
        "write":["sub/empty","LCEReborn"],"remove":["old"]});
    let mut bytes = b"LCEUPD1\n".to_vec();
    block(&mut bytes, &serde_json::to_vec(&header)?);
    let start = bytes.len();
    for part in data.chunks(CHUNK) {
        let mut z = ZlibEncoder::new(Vec::new(), Compression::fast());
        z.write_all(part)?;
        block(&mut bytes, &z.finish()?);
    }
    let extract = |mut input: &[u8], dir: &Path, target: &[u8]| {
        unpack(
            &mut input,
            dir,
            &patch,
            &new,
            target,
            &Job::default(),
            &mut Progress::new(&mut |_| {}),
        )
    };
    let d = tempdir()?;
    let entries = extract(&bytes, d.path(), &raw)?;
    assert_eq!(entries.len(), 4);
    assert_eq!(fs::read(d.path().join("LCEReborn"))?, data);
    assert_eq!(fs::read(d.path().join(LOCAL))?, raw);
    assert_eq!(fs::metadata(d.path().join("sub/empty"))?.len(), 0);
    assert!(!d.path().join("LCERebornLauncher").exists());
    assert!(extract(&bytes, tempdir()?.path(), &base).is_err());
    assert!(extract(&bytes[..bytes.len() - 1], tempdir()?.path(), &raw).is_err());
    for index in [0, 8, start, start + 4, bytes.len() - 1] {
        let mut bad = bytes.clone();
        bad[index] ^= 255;
        assert!(extract(&bad, tempdir()?.path(), &raw).is_err());
    }
    bytes.push(0);
    assert!(extract(&bytes, tempdir()?.path(), &raw).is_err());
    Ok(())
}

#[test]
fn channels_and_numeric_nightly_order() -> Result<()> {
    let a = "v1.3.9-nightly.20261218.9";
    let b = "v1.3.9-nightly.20261218.10";
    assert!(release::newer(b, a)?);
    assert!(!release::newer(a, b)?);
    assert!(!release::newer(a, a)?);
    assert!(release::newer("v1.3.9", a)?);
    assert!(release::newer("v1.4.0", b)?);
    assert!(release::newer(b, "v1.3.8")?);
    assert!(!release::newer(b, "v1.4.0")?);
    assert!(release::newer("v1.4.0-beta.1", b).is_err());
    Ok(())
}
