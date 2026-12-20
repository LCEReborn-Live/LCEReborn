use super::*;
use std::io::{Seek, Write};
use tempfile::{tempdir, tempfile};
use zip::write::SimpleFileOptions;

fn make_zip(entries: &[(&str, &[u8])]) -> File {
    let mut zip = zip::ZipWriter::new(tempfile().unwrap());
    for (name, data) in entries {
        zip.start_file(*name, SimpleFileOptions::default()).unwrap();
        zip.write_all(data).unwrap();
    }
    zip.finish().unwrap()
}
fn make_tar(symlink: bool) -> File {
    let mut ar = tar::Builder::new(flate2::write::GzEncoder::new(
        tempfile().unwrap(),
        flate2::Compression::fast(),
    ));
    let mut hdr = tar::Header::new_gnu();
    hdr.set_mode(0o755);
    if symlink {
        hdr.set_entry_type(tar::EntryType::Symlink);
        hdr.set_link_name("../outside").unwrap();
    }
    let bytes: &[u8] = if symlink { b"" } else { b"linux launcher" };
    hdr.set_size(bytes.len() as u64);
    hdr.set_cksum();
    ar.append_data(&mut hdr, "LCEReborn/LCERebornLauncher", bytes)
        .unwrap();
    ar.into_inner().unwrap().finish().unwrap()
}
#[test]
fn clean_install_and_selective_removal() -> Result<()> {
    let temp = tempdir()?;
    let stage = temp.path().join("tmp");
    fs::create_dir(&stage)?;
    let root = temp.path().join(DIR);
    let state = temp.path().join("config/receipt.json");
    let job = Job::default();
    let mut cb = |_: Update| {};
    let mut p = Progress::new(&mut cb);
    let mut zip = make_zip(&[
        ("LCERebornLauncher.exe", b"app"),
        ("assets/keep.txt", b"before"),
        ("assets/drop.txt", b"test"),
    ]);
    {
        let _guard = job.begin()?;
        let list = archive::unpack(&mut zip, &stage, Package::Win, &job, &mut p)?;
        assert_eq!(list.len(), 3);
        commit(
            &root,
            &stage,
            &state,
            list,
            Package::Win,
            "v-test".into(),
            false,
            &job,
            &mut p,
        )?;
        assert!(read_receipt(&state)?.is_some());
        assert!(!job.cancel());
    }
    assert!(check_empty(&root).is_err());
    fs::write(root.join("assets/keep.txt"), "change")?;
    fs::write(root.join("world.sav"), "my world")?;
    let _guard = job.begin()?;
    let result = remove_from(&state, &job, &mut p)?;
    assert!(result.warning.is_some());
    assert_eq!(fs::read(root.join("world.sav"))?, b"my world");
    assert_eq!(fs::read(root.join("assets/keep.txt"))?, b"change");
    assert!(!root.join("LCERebornLauncher.exe").exists() && !root.join("assets/drop.txt").exists());
    assert!(!state.exists());
    Ok(())
}
#[test]
fn linux_archive_and_mode() -> Result<()> {
    let temp = tempdir()?;
    let job = Job::default();
    let list = archive::unpack(
        &mut make_tar(false),
        temp.path(),
        Package::Linux,
        &job,
        &mut Progress::new(&mut |_| {}),
    )?;
    assert_eq!(list[0].path, "LCERebornLauncher");
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        assert_ne!(
            fs::metadata(temp.path().join(&list[0].path))?
                .permissions()
                .mode()
                & 0o111,
            0
        );
    }
    Ok(())
}
#[test]
fn reject_bad_archives_and_paths() {
    for bad in [
        "../a",
        "b/../c",
        "C:/windows",
        "\\a",
        "/tmp/x",
        "data\\foo",
        "a:bad",
        "aux.txt",
        "a./b",
        "data//b",
        "a/./b",
    ] {
        assert!(archive::relative(bad).is_err());
    }
    let d = tempdir().unwrap();
    let job = Job::default();
    let mut cb = |_: Update| {};
    let mut p = Progress::new(&mut cb);
    let mut bad = make_zip(&[("../outside", b"x")]);
    let dir = tempfile::tempdir_in(d.path()).unwrap();
    assert!(archive::unpack(&mut bad, dir.path(), Package::Win, &job, &mut p).is_err());
    assert!(!d.path().join("outside").exists());
    assert!(archive::unpack(
        &mut make_tar(true),
        dir.path(),
        Package::Linux,
        &job,
        &mut p
    )
    .is_err());
    let mut zip = make_zip(&[("test", b"foo")]);
    assert!(archive::unpack(&mut zip, dir.path(), Package::Win, &job, &mut p).is_err());
}
#[test]
fn can_cancel_and_restart() -> Result<()> {
    let job = Job::default();
    let d = tempdir()?;
    {
        let _guard = job.begin()?;
        assert!(job.begin().is_err());
        assert!(job.cancel());
        let mut zip = make_zip(&[("LCERebornLauncher.exe", b"foo")]);
        assert!(archive::unpack(
            &mut zip,
            d.path(),
            Package::Win,
            &job,
            &mut Progress::new(&mut |_| {})
        )
        .is_err());
        assert!(job.commit().is_err());
        assert!(fs::read_dir(d.path())?.next().is_none());
    }
    let _guard = job.begin()?;
    assert!(!job.cancelled());
    Ok(())
}

#[test]
fn removal_rolls_back_when_receipt_publication_fails() -> Result<()> {
    let temp = tempdir()?;
    let root = temp.path().join(DIR);
    fs::create_dir(&root)?;
    fs::write(root.join("game"), b"game")?;
    fs::write(root.join("world.sav"), b"personal")?;
    let receipt = temp.path().join("receipt.json");
    let record = Receipt { schema: 1, root: root.clone(), version: "v1.0.0".into(),
        shortcut: None, files: vec![Entry { path: "game".into(), size: 4,
            digest: file_hash(&root.join("game"))?, executable: false }] };
    fs::write(&receipt, serde_json::to_vec(&record)?)?;
    let job = Job::default();
    let _guard = job.begin()?;
    let mut changed = false;
    let mut callback = |_: Update| {
        if !changed {
            fs::remove_file(&receipt).unwrap();
            fs::create_dir(&receipt).unwrap();
            changed = true;
        }
    };
    assert!(remove_from(&receipt, &job, &mut Progress::new(&mut callback)).is_err());
    assert_eq!(fs::read(root.join("game"))?, b"game");
    assert_eq!(fs::read(root.join("world.sav"))?, b"personal");
    Ok(())
}
#[cfg(unix)]
#[test]
fn never_follow_link_on_removal() -> Result<()> {
    let d = tempdir()?;
    let outside = tempdir()?;
    fs::write(outside.path().join("test"), "data")?;
    std::os::unix::fs::symlink(outside.path(), d.path().join("assets"))?;
    let e = Entry {
        path: "assets/test".into(),
        executable: false,
        digest: file_hash(&outside.path().join("test"))?,
        size: 4,
    };
    assert!(owned_file(d.path(), &e)?.is_none());
    Ok(())
}
#[test]
#[ignore = "downloads a release into a temporary directory; never runs the game"]
fn real_package() -> Result<()> {
    let pkg = match std::env::var("LCE_TEST_PACKAGE").as_deref() {
        Ok("linux") => Package::Linux,
        Ok("windows") => Package::Win,
        _ => Package::current()?,
    };
    let d = tempdir()?;
    let stage = d.path().join("payload");
    fs::create_dir(&stage)?;
    let root = d.path().join(DIR);
    let receipt = d.path().join("test/receipt.json");
    let mut file = tempfile()?;
    let job = Job::default();
    let mut last = 255;
    let mut cb = |u: Update| {
        if u.percent != last {
            println!("{} {}%", u.stage, u.percent);
            last = u.percent;
        }
    };
    let mut p = Progress::new(&mut cb);
    let _guard = job.begin()?;
    let release = release::resolve(pkg, &job, false)?;
    release::download(&release, &mut file, &job, &mut p)?;
    println!("verified {}", file.stream_position()?);
    let files = archive::unpack(&mut file, &stage, pkg, &job, &mut p)?;
    println!("{} files", files.len());
    commit(
        &root,
        &stage,
        &receipt,
        files,
        pkg,
        release.tag,
        false,
        &job,
        &mut p,
    )?;
    assert!(root.join(pkg.launcher()).is_file() && receipt.is_file());
    Ok(())
}

#[test]
#[ignore = "requires two locally verified portable archives, never runs the game"]
fn local_release_upgrade() -> Result<()> {
    let pkg = match std::env::var("LCE_TEST_PACKAGE")?.as_str() {
        "linux" => Package::Linux,
        "windows" => Package::Win,
        _ => bail!("Expected windows or linux"),
    };
    let dir = tempdir()?;
    let root = dir.path().join(DIR);
    let state = dir.path().join("config/receipt.json");
    let stage = dir.path().join("payload");
    let job = Job::default();
    let mut callback = |_: Update| {};
    let mut progress = Progress::new(&mut callback);
    {
        let _guard = job.begin()?;
        fs::create_dir(&stage)?;
        let mut zip = File::open(std::env::var("LCE_TEST_OLD")?)?;
        let old = archive::unpack(&mut zip, &stage, pkg, &job, &mut progress)?;
        println!("Installed {} files from first archive", old.len());
        commit(
            &root,
            &stage,
            &state,
            old,
            pkg,
            "v1.3.8".into(),
            false,
            &job,
            &mut progress,
        )?;
    }
    let custom = ["saves/test-world.dat", "mods/local.zip", "settings.test"];
    for p in custom {
        let target = root.join(p);
        fs::create_dir_all(target.parent().unwrap())?;
        File::create_new(target)?.write_all(b"custom")?;
    }
    {
        let _guard = job.begin()?;
        fs::create_dir(&stage)?;
        let mut zip = File::open(std::env::var("LCE_TEST_NEW")?)?;
        let files = archive::unpack(&mut zip, &stage, pkg, &job, &mut progress)?;
        let old = read_receipt(&state)?.unwrap();
        let res = maintenance::apply(
            &state,
            old,
            dir.path(),
            files,
            "v1.3.9".into(),
            &job,
            &mut progress,
        )?;
        assert!(res.warning.is_none());
        let new = read_receipt(&state)?.unwrap();
        assert_eq!(new.version, "v1.3.9");
        for e in &new.files {
            assert!(
                owned_file(&root, e)?.is_some(),
                "Missing or changed {}",
                e.path
            );
        }
        println!("Verified all {} files after update", new.files.len());
        for p in custom {
            assert_eq!(fs::read(root.join(p))?, b"custom");
        }
    }
    let _guard = job.begin()?;
    remove_from(&state, &job, &mut progress)?;
    for p in custom {
        assert_eq!(fs::read(root.join(p))?, b"custom");
    }
    assert!(!state.exists() && !root.join(pkg.launcher()).exists());
    println!("Uninstalled and retained test save, mod and settings");
    Ok(())
}

#[test]
fn stable_update_order() -> Result<()> {
    assert!(release::newer("v1.3.10", "v1.3.9")?);
    assert!(!release::newer("v1.3.9", "1.3.9")?);
    assert!(!release::newer("v1.3.9", "v1.4.0")?);
    assert!(release::newer("v1.4.0-nightly.1", "v1.3.9")?);
    assert!(release::newer("v1.4.0", "v1.3.9-nightly.20261219.4")?);
    assert!(!release::newer("v1.4.0-nightly.1", "v1.4.0")?);
    for tag in [
        "game-assets",
        "update-manifests",
        "v1.4.0-beta",
    ] {
        assert!(release::newer(tag, "v1.3.9").is_err());
    }
    Ok(())
}

#[test]
fn concurrent_setups_are_exclusive() -> Result<()> {
    let dir = tempdir()?;
    let receipt = dir.path().join("receipt");
    let held = setup_lock(&receipt)?;
    assert!(setup_lock(&receipt).is_err());
    drop(held);
    setup_lock(&receipt)?;
    Ok(())
}

const LAUNCHER: &str = "LCERebornLauncher.exe";

fn upgrade_fixture(dir: &Path) -> Result<(PathBuf, Receipt, Vec<Entry>)> {
    let root = dir.join(DIR);
    let stage = dir.join("payload");
    let state = dir.join("receipt.json");
    fs::create_dir(&root)?;
    fs::create_dir(&stage)?;
    let job = Job::default();
    let files = archive::unpack(
        &mut make_zip(&[
            (LAUNCHER, b"old"),
            ("game.ini", b"defaults"),
            ("old.dat", b"obsolete"),
            ("retired.cfg", b"defaults"),
        ]),
        &root,
        Package::Win,
        &job,
        &mut Progress::new(&mut |_| {}),
    )?;
    let record = Receipt {
        schema: 1,
        root,
        version: "v1.3.8".into(),
        files,
        shortcut: Some("original".into()),
    };
    fs::write(&state, serde_json::to_vec(&record)?)?;
    let next = archive::unpack(
        &mut make_zip(&[
            (LAUNCHER, b"new"),
            ("game.ini", b"defaults"),
            ("assets/new.dat", b"new asset"),
            ("z-last.dat", b"last"),
        ]),
        &stage,
        Package::Win,
        &job,
        &mut Progress::new(&mut |_| {}),
    )?;
    Ok((state, record, next))
}

#[test]
fn update_respects_user_files_and_shortcut() -> Result<()> {
    let d = tempdir()?;
    let (state, old, files) = upgrade_fixture(d.path())?;
    let root = old.root.clone();
    fs::write(root.join("game.ini"), b"custom config")?;
    fs::write(root.join("retired.cfg"), b"edited")?;
    fs::write(root.join("world.sav"), b"saved")?;
    let job = Job::default();
    let _guard = job.begin()?;
    maintenance::apply(
        &state,
        old,
        d.path(),
        files,
        "v1.3.9".into(),
        &job,
        &mut Progress::new(&mut |_| {}),
    )?;
    let record = read_receipt(&state)?.unwrap();
    assert_eq!(record.version, "v1.3.9");
    assert_eq!(record.shortcut.as_deref(), Some("original"));
    assert_eq!(fs::read(root.join(LAUNCHER))?, b"new");
    assert_eq!(fs::read(root.join("assets/new.dat"))?, b"new asset");
    assert!(!root.join("old.dat").exists());
    assert_eq!(fs::read(root.join("game.ini"))?, b"custom config");
    assert_eq!(fs::read(root.join("retired.cfg"))?, b"edited");
    assert_eq!(fs::read(root.join("world.sav"))?, b"saved");
    assert!(!job.cancel());
    Ok(())
}

#[test]
fn reject_conflicts_and_cancel_before_mutation() -> Result<()> {
    for choice in ["cancel", "local edit", "new path occupied"] {
        let d = tempdir()?;
        let (state, old, files) = upgrade_fixture(d.path())?;
        let job = Job::default();
        let _guard = job.begin()?;
        let root = old.root.clone();
        match choice {
            "cancel" => assert!(job.cancel()),
            "local edit" => fs::write(root.join(LAUNCHER), b"modified")?,
            _ => fs::write(root.join("z-last.dat"), b"my data")?,
        }
        let before = fs::read(root.join(LAUNCHER))?;
        assert!(maintenance::apply(
            &state,
            old,
            d.path(),
            files,
            "v1.3.9".into(),
            &job,
            &mut Progress::new(&mut |_| {})
        )
        .is_err());
        assert_eq!(fs::read(root.join(LAUNCHER))?, before);
        assert_eq!(fs::read(root.join("old.dat"))?, b"obsolete");
        assert!(!root.join("assets").exists());
        if choice == "new path occupied" {
            assert_eq!(fs::read(root.join("z-last.dat"))?, b"my data");
        }
        assert_eq!(read_receipt(&state)?.unwrap().version, "v1.3.8");
    }
    Ok(())
}

#[test]
fn failed_publication_reverses_all_prior_changes() -> Result<()> {
    let d = tempdir()?;
    let (state, old, files) = upgrade_fixture(d.path())?;
    let job = Job::default();
    let _guard = job.begin()?;
    let root = old.root.clone();
    // Force an actual filesystem failure after file replacement, addition and removal.
    fs::remove_file(d.path().join("payload/z-last.dat"))?;
    let result = maintenance::apply(
        &state,
        old,
        d.path(),
        files,
        "v1.3.9".into(),
        &job,
        &mut Progress::new(&mut |_| {}),
    );
    assert!(result.err().unwrap().to_string().contains("rolled back"));
    assert_eq!(read_receipt(&state)?.unwrap().version, "v1.3.8");
    assert_eq!(fs::read(root.join(LAUNCHER))?, b"old");
    assert_eq!(fs::read(root.join("old.dat"))?, b"obsolete");
    assert_eq!(fs::read(root.join("retired.cfg"))?, b"defaults");
    assert!(!root.join("assets").exists());
    Ok(())
}

#[cfg(unix)]
#[test]
fn update_rejects_linked_directories() -> Result<()> {
    let d = tempdir()?;
    let outside = tempdir()?;
    let (state, old, files) = upgrade_fixture(d.path())?;
    std::os::unix::fs::symlink(outside.path(), old.root.join("assets"))?;
    let job = Job::default();
    let _guard = job.begin()?;
    assert!(maintenance::apply(
        &state,
        old,
        d.path(),
        files,
        "v1.3.9".into(),
        &job,
        &mut Progress::new(&mut |_| {})
    )
    .is_err());
    assert!(fs::read_dir(outside.path())?.next().is_none());
    Ok(())
}

#[test]
#[ignore = "requires a verified local nightly portable archive and the published patch on GitHub"]
fn live_patch_upgrade() -> Result<()> {
    let pkg = match std::env::var("LCE_TEST_PACKAGE")?.as_str() {
        "linux" => Package::Linux,
        "windows" => Package::Win,
        "linux-arm64" => Package::LinuxArm,
        _ => bail!("Unexpected test platform"),
    };
    let d = tempdir()?;
    let root = d.path().join(DIR);
    let receipt = d.path().join("test/receipt.json");
    let stage = d.path().join("payload");
    fs::create_dir(&stage)?;
    let job = Job::default();
    {
        let _guard = job.begin()?;
        let mut file = File::open(std::env::var("LCE_TEST_OLD")?)?;
        let files = archive::unpack(
            &mut file,
            &stage,
            pkg,
            &job,
            &mut Progress::new(&mut |_| {}),
        )?;
        let data: serde_json::Value =
            serde_json::from_reader(File::open(stage.join("lce-install.json"))?)?;
        let version = data["version"].as_str().context("No version")?.to_string();
        println!("Testing {pkg:?} from {version} ({} files)", files.len());
        commit(
            &root,
            &stage,
            &receipt,
            files,
            pkg,
            version,
            false,
            &job,
            &mut Progress::new(&mut |_| {}),
        )?;
    }
    let base = read_receipt(&receipt)?.unwrap();
    let save = root.join("saves/test-world.dat");
    fs::create_dir_all(save.parent().unwrap())?;
    File::create_new(&save)?.write_all(b"test world")?;
    let mut bytes = 0;
    let mut last = "";
    let mut cb = |u: Update| {
        if last != u.stage {
            println!("{} {}", u.stage, u.total);
            last = u.stage;
        }
        assert_ne!(u.stage, "Downloading game files");
        if u.stage == "Downloading changed files" {
            bytes = u.done;
        }
    };
    {
        let _guard = job.begin()?;
        let result = delta::update(&receipt, base, pkg, &job, &mut Progress::new(&mut cb))?
            .context("An older build is required")?;
        println!("{} downloaded {} bytes", result.version, bytes);
        assert!(bytes > 0);
    }
    let new = read_receipt(&receipt)?.unwrap();
    for file in &new.files {
        assert!(
            owned_file(&root, file)?.is_some(),
            "File mismatch {}",
            file.path
        );
        #[cfg(unix)]
        if pkg != Package::Win {
            use std::os::unix::fs::PermissionsExt;
            let mode = fs::metadata(root.join(&file.path))?.permissions().mode();
            assert_eq!(
                mode & 0o111 != 0,
                file.executable,
                "Mode mismatch {}",
                file.path
            );
        }
    }
    println!("Verified {} files", new.files.len());
    {
        let _guard = job.begin()?;
        assert!(
            delta::update(&receipt, new, pkg, &job, &mut Progress::new(&mut |_| {}))?.is_none()
        );
    }
    let _guard = job.begin()?;
    remove_from(&receipt, &job, &mut Progress::new(&mut |_| {}))?;
    assert_eq!(fs::read(save)?, b"test world");
    assert!(!root.join(pkg.launcher()).exists());
    Ok(())
}
