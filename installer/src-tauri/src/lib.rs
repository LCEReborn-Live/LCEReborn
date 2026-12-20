mod archive;
mod delta;
mod registration;
pub mod update_path;
mod maintenance;
pub mod release;
mod shortcut;

use anyhow::{bail, ensure, Context, Result};
use archive::Entry;
use release::Package;
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::{
    fs::{self, File},
    io::{ErrorKind, Read},
    path::{Path, PathBuf},
    sync::atomic::{AtomicU8, Ordering},
    time::Instant,
};
const DIR: &str = "LCEReborn Live";
const IDLE: u8 = 0;
const RUNNING: u8 = 1;
const CANCEL: u8 = 2;
const APPLY: u8 = 3;

#[derive(Default)]
pub struct Job(AtomicU8);
pub struct Guard<'a>(&'a Job);
impl Drop for Guard<'_> {
    fn drop(&mut self) {
        self.0 .0.store(IDLE, Ordering::SeqCst)
    }
}
impl Job {
    pub fn begin(&self) -> Result<Guard<'_>> {
        ensure!(
            self.0
                .compare_exchange(IDLE, RUNNING, Ordering::SeqCst, Ordering::SeqCst)
                .is_ok(),
            "An operation is already running."
        );
        Ok(Guard(self))
    }
    pub fn active(&self) -> bool {
        self.0.load(Ordering::SeqCst) != IDLE
    }
    pub fn cancelled(&self) -> bool {
        self.0.load(Ordering::SeqCst) == CANCEL
    }
    pub fn cancel(&self) -> bool {
        self.0
            .compare_exchange(RUNNING, CANCEL, Ordering::SeqCst, Ordering::SeqCst)
            .is_ok()
            || self.cancelled()
    }
    pub fn check(&self) -> Result<()> {
        ensure!(!self.cancelled(), "Cancelled");
        Ok(())
    }
    fn commit(&self) -> Result<()> {
        ensure!(
            self.0
                .compare_exchange(RUNNING, APPLY, Ordering::SeqCst, Ordering::SeqCst)
                .is_ok(),
            "Cancelled"
        );
        Ok(())
    }
}

#[derive(Serialize, Clone, Debug)]
pub struct Update {
    stage: &'static str,
    percent: u8,
    done: u64,
    total: u64,
}
pub struct Progress<'a> {
    callback: &'a mut dyn FnMut(Update),
    last: Option<(Instant, &'static str, u8)>,
}
impl<'a> Progress<'a> {
    pub fn new(callback: &'a mut dyn FnMut(Update)) -> Self {
        Self {
            callback,
            last: None,
        }
    }
    fn send(&mut self, stage: &'static str, percent: u8, done: u64, total: u64) {
        if let Some((at, s, p)) = self.last {
            if s == stage && p == percent && at.elapsed().as_millis() < 150 {
                return;
            }
        }
        self.last = Some((Instant::now(), stage, percent));
        (self.callback)(Update {
            stage,
            percent,
            done,
            total,
        });
    }
}

#[derive(Serialize, Deserialize)]
struct Receipt {
    schema: u8,
    root: PathBuf,
    version: String,
    files: Vec<Entry>,
    shortcut: Option<String>,
}
#[derive(Serialize)]
pub struct Info {
    pub uninstall_requested: bool,
    pub path: PathBuf,
    pub installed: bool,
    pub version: Option<String>,
    pub shortcut: bool,
}
#[derive(Serialize)]
pub struct Outcome {
    pub version: String,
    pub path: PathBuf,
    pub warning: Option<String>,
}

#[derive(Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Action {
    Install,
    #[serde(rename = "install-nightly")]
    InstallNightly,
    Update,
    ChannelUpdate { nightly: bool },
    Repair { tag: String, bytes: u64 },
    Uninstall,
}

fn setup_lock(receipt: &Path) -> Result<File> {
    let dir = receipt.parent().context("Missing setup directory")?;
    fs::create_dir_all(dir)?;
    let lock = File::options()
        .read(true)
        .write(true)
        .create(true)
        .truncate(false)
        .open(dir.join("setup.lock"))?;
    lock.try_lock()
        .context("Another copy of Setup is busy. Close it and retry.")?;
    Ok(lock)
}

// Only the receipt on disk selects an existing installation. The UI snapshot
// guards against acting on a different installation after a second setup ran.
pub fn run(
    action: Action,
    root: &Path,
    expected_version: Option<&str>,
    shortcut: bool,
    job: &Job,
    progress: &mut Progress<'_>,
) -> Result<Option<Outcome>> {
    ensure!(!matches!(action, Action::Uninstall)
        || std::env::args_os().skip(1).any(|arg| arg == "--uninstall"),
        "Start Setup with --uninstall to remove the installation.");
    let receipt = receipt_path()?;
    let _lock = setup_lock(&receipt)?;
    if matches!(action, Action::Install | Action::InstallNightly) {
        let mut outcome = install(
            root,
            shortcut,
            matches!(action, Action::InstallNightly),
            job,
            progress,
        )?;
        if let Err(error) = registration::register(&outcome.path, &outcome.version) {
            outcome.warning = Some(format!("Game installed. Windows registration needs retry: {error:#}"));
        }
        return Ok(Some(outcome));
    }
    let old = match read_receipt(&receipt)? {
        Some(old) => old,
        None => {
            let old = delta::legacy(root, Package::current()?, Some(job))?
                .context("Installation not found. Reopen Setup.")?;
            ensure!(Some(old.version.as_str()) == expected_version,
                "Installation changed. Reopen Setup to refresh it.");
            job.check()?;
            let mut pending = tempfile::NamedTempFile::new_in(receipt.parent().unwrap())?;
            serde_json::to_writer(pending.as_file_mut(), &old)?;
            pending.as_file().sync_all()?;
            pending.persist_noclobber(&receipt).context("Could not adopt legacy installation")?;
            old
        }
    };
    ensure!(
        Some(old.version.as_str()) == expected_version && old.root == root,
        "Installation changed. Reopen Setup to refresh it."
    );
    if matches!(action, Action::Uninstall) {
        let mut outcome = remove_from(&receipt, job, progress)?;
        if let Err(error) = registration::remove(root) {
            outcome.warning = Some(format!("Game removed. Windows registration cleanup failed: {error:#}"));
        }
        return Ok(Some(outcome));
    }
    ensure!(old.root.is_dir(), "The installation folder is missing.");
    let version = old.version.clone();
    let mut outcome = if let Action::Repair { tag, bytes } = action {
        let pkg = Package::current()?;
        let download = release::resolve(pkg, job, tag.contains("-nightly."))?;
        ensure!(download.tag == tag && download.size == bytes,
            "The available package changed. Check for updates again to confirm its new size.");
        let (stage, files) = stage_package(root, pkg, &download, job, progress)?;
        Some(maintenance::apply(&receipt, old, &stage.path().join("payload"), files,
            download.tag, job, progress)?)
    } else {
        let nightly = match action {
            Action::ChannelUpdate { nightly } => nightly,
            _ => old.version.contains("-nightly."),
        };
        delta::update_channel(&receipt, old, Package::current()?, nightly, job, progress)?
    };
    let installed_version = outcome.as_ref().map(|o| o.version.as_str()).unwrap_or(&version);
    if let Err(error) = registration::register(root, installed_version) {
        let result = outcome.get_or_insert(Outcome { version: version.clone(), path: root.to_owned(), warning: None });
        result.warning = Some(format!("Windows registration needs retry: {error:#}"));
    }
    Ok(outcome)
}

pub fn default_root() -> Result<PathBuf> {
    if let Some(root) = registration::discover()? {
        valid_root(&root)?;
        return Ok(root);
    }
    let parent = if cfg!(windows) {
        dirs::data_local_dir()
            .context("Local app data unavailable")?
            .join("Programs")
    } else {
        dirs::home_dir()
            .context("Home directory unavailable")?
            .join(if cfg!(target_os = "macos") {
                "Applications"
            } else {
                "Games"
            })
    };
    Ok(parent.join(DIR))
}
pub fn chosen_root(parent: &Path) -> PathBuf {
    if parent.file_name().is_some_and(|s| s == DIR) {
        parent.to_owned()
    } else {
        parent.join(DIR)
    }
}
pub fn receipt_path() -> Result<PathBuf> {
    Ok(dirs::config_dir()
        .context("Cannot find configuration folder")?
        .join("xyz.lcereborn.live.setup")
        .join("installation-v1.json"))
}
fn link(m: &fs::Metadata) -> bool {
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        m.file_attributes() & 0x400 != 0
    }
    #[cfg(not(windows))]
    {
        m.is_symlink()
    }
}
fn valid_root(path: &Path) -> Result<()> {
    ensure!(
        path.is_absolute()
            && path.file_name().is_some_and(|s| s == DIR)
            && !path
                .components()
                .any(|c| matches!(c, std::path::Component::ParentDir))
            && path
                .to_str()
                .is_some_and(|s| !s.chars().any(char::is_control)),
        "Invalid install folder."
    );
    match fs::symlink_metadata(path) {
        Ok(m) => ensure!(
            !link(&m) && m.is_dir(),
            "Select a regular folder, not a link."
        ),
        Err(e) if e.kind() == ErrorKind::NotFound => (),
        Err(e) => return Err(e.into()),
    }
    Ok(())
}
fn read_receipt(path: &Path) -> Result<Option<Receipt>> {
    let m = match fs::symlink_metadata(path) {
        Err(e) if e.kind() == ErrorKind::NotFound => return Ok(None),
        x => x?,
    };
    ensure!(
        m.is_file() && !link(&m) && m.len() <= 96 * 1024 * 1024,
        "Invalid installer receipt."
    );
    let receipt: Receipt = serde_json::from_reader(File::open(path)?)?;
    ensure!(receipt.schema == 1, "Unsupported installation receipt.");
    valid_root(&receipt.root)?;
    Ok(Some(receipt))
}
pub fn info(selected: &Path) -> Result<Info> {
    let installed = match read_receipt(&receipt_path()?)? {
        Some(record) => Some(record),
        None => delta::legacy(selected, Package::current()?, None)?,
    };
    let uninstall_requested = std::env::args_os().skip(1).any(|arg| arg == "--uninstall");
    let shortcut = dirs::desktop_dir().is_some_and(|p| p.is_dir());
    Ok(match installed {
        Some(r) => Info {
            uninstall_requested,
            path: r.root,
            installed: true,
            version: Some(r.version),
            shortcut,
        },
        None => Info {
            uninstall_requested,
            path: selected.to_owned(),
            installed: false,
            version: None,
            shortcut,
        },
    })
}
fn file_hash(path: &Path) -> Result<String> {
    let mut file = File::open(path)?;
    let mut h = Sha256::new();
    let mut buf = [0; 65536];
    loop {
        let n = file.read(&mut buf)?;
        if n == 0 {
            break;
        }
        h.update(&buf[..n]);
    }
    Ok(format!("{:x}", h.finalize()))
}
fn check_empty(path: &Path) -> Result<()> {
    valid_root(path)?;
    if path.try_exists()? && fs::read_dir(path)?.next().is_some() {
        bail!("This folder already contains files. Choose another location in Options.");
    }
    Ok(())
}
fn install(
    root: &Path,
    want_shortcut: bool,
    nightly: bool,
    job: &Job,
    progress: &mut Progress<'_>,
) -> Result<Outcome> {
    let pkg = Package::current()?;
    let receipt = receipt_path()?;
    ensure!(
        read_receipt(&receipt)?.is_none(),
        "LCEReborn is already installed."
    );
    check_empty(root)?;
    progress.send("Checking latest release", 0, 0, 0);
    let download = release::resolve(pkg, job, nightly)?;
    let (stage, files) = stage_package(root, pkg, &download, job, progress)?;
    commit(
        root,
        &stage.path().join("payload"),
        &receipt,
        files,
        pkg,
        download.tag,
        want_shortcut,
        job,
        progress,
    )
}

fn stage_package(
    root: &Path,
    pkg: Package,
    download: &release::Download,
    job: &Job,
    progress: &mut Progress<'_>,
) -> Result<(tempfile::TempDir, Vec<Entry>)> {
    let parent = root.parent().context("Missing parent")?;
    fs::create_dir_all(parent)?;
    let stage = tempfile::Builder::new()
        .prefix(".lce-setup-")
        .tempdir_in(parent)?;
    let mut package = tempfile::tempfile_in(stage.path())?;
    release::download(download, &mut package, job, progress)?;
    let app = stage.path().join("payload");
    fs::create_dir(&app)?;
    let files =
        archive::unpack(&mut package, &app, pkg, job, progress).context("Extraction failed")?;
    drop(package);
    job.check()?;
    Ok((stage, files))
}

#[allow(clippy::too_many_arguments)]
fn commit(
    root: &Path,
    staged: &Path,
    receipt: &Path,
    files: Vec<Entry>,
    pkg: Package,
    version: String,
    want_shortcut: bool,
    job: &Job,
    progress: &mut Progress<'_>,
) -> Result<Outcome> {
    check_empty(root)?;
    let config = receipt.parent().context("Missing configuration path")?;
    fs::create_dir_all(config)?;
    let mut file = tempfile::NamedTempFile::new_in(config)?;
    job.commit()?;
    progress.send("Finishing setup", 99, 0, 0);
    let mut warning = None;
    let shortcut = if want_shortcut {
        match shortcut::create(&root.join(pkg.launcher())) {
            Ok(hash) => hash,
            Err(e) => {
                warning = Some(format!("Shortcut skipped. {e}"));
                None
            }
        }
    } else {
        None
    };
    let record = Receipt {
        schema: 1,
        root: root.into(),
        version: version.clone(),
        files,
        shortcut,
    };
    let result = (|| -> Result<()> {
        serde_json::to_writer(file.as_file_mut(), &record)?;
        file.as_file().sync_all()?;
        file.persist_noclobber(receipt)
            .context("Cannot reserve installation receipt")?;
        // Publish a complete tree in a same-filesystem rename. Never merge or
        // recursively replace another installation or user data.
        let moved = (|| -> Result<()> {
            if root.try_exists()? {
                fs::remove_dir(root)?;
            }
            fs::rename(staged, root)?;
            Ok(())
        })();
        if let Err(e) = moved {
            let _ = fs::remove_file(receipt);
            return Err(e.context("Could not publish installation"));
        }
        Ok(())
    })();
    if result.is_err() {
        if let Some(ref hash) = record.shortcut {
            let _ = shortcut::remove(hash, root);
        }
    }
    result?;
    progress.send("Complete", 100, 0, 0);
    Ok(Outcome {
        version,
        path: root.to_owned(),
        warning,
    })
}

// Resolve only previously installed regular files. Check every directory
// component to avoid following symlinks or Windows reparse points.
fn owned_file(root: &Path, entry: &Entry) -> Result<Option<PathBuf>> {
    let rel = archive::relative(&entry.path)?;
    let mut cursor = root.to_owned();
    for part in rel.components() {
        cursor.push(part);
        let m = match fs::symlink_metadata(&cursor) {
            Ok(m) => m,
            Err(e) if e.kind() == ErrorKind::NotFound => return Ok(None),
            Err(e) => return Err(e.into()),
        };
        if link(&m) {
            return Ok(None);
        }
    }
    let m = fs::symlink_metadata(&cursor)?;
    if !m.is_file() || m.len() != entry.size || file_hash(&cursor)? != entry.digest {
        return Ok(None);
    }
    Ok(Some(cursor))
}
fn remove_from(receipt: &Path, job: &Job, progress: &mut Progress<'_>) -> Result<Outcome> {
    let record = read_receipt(receipt)?.context("No managed installation found.")?;
    let root = &record.root;
    let mut dirs = std::collections::BTreeSet::new();
    let backup = tempfile::Builder::new().prefix(".lce-uninstall-")
        .tempdir_in(root.parent().context("Missing installation parent")?)?;
    let mut moves = Vec::new();
    // Validate the complete removal set before changing the installation.
    for entry in &record.files {
        job.check()?;
        if let Some(path) = owned_file(root, entry)? {
            moves.push((path, backup.path().join(archive::relative(&entry.path)?), entry));
        }
    }
    job.commit()?;
    let saved = backup.keep();
    let mut moved = 0usize;
    let removal = (|| -> Result<()> {
    let total = record.files.len() as u64;
    for (i, (path, destination, entry)) in moves.iter().enumerate() {
        progress.send(
            "Removing installed files",
            (i as u64 * 99 / total.max(1)) as u8,
            i as u64,
            total,
        );
            ensure!(owned_file(root, entry)?.as_ref() == Some(path),
                "Installation changed during removal");
            fs::create_dir_all(destination.parent().context("Missing backup parent")?)?;
            fs::rename(path, destination).context("Close LCEReborn and retry removal")?;
            moved += 1;
            for ancestor in path.ancestors().skip(1).take_while(|p| *p != root) {
                dirs.insert(ancestor.to_owned());
            }
    }
    fs::remove_file(receipt)?;
    Ok(())
    })();
    if let Err(error) = removal {
        for (path, destination, _) in moves[..moved].iter().rev() {
            if path.exists() || fs::rename(destination, path).is_err() {
                bail!("{error:#}. Removal rollback incomplete; backups retained at {}", saved.display());
            }
        }
        let _ = fs::remove_dir_all(&saved);
        return Err(error.context("Removal rolled back"));
    }
    for p in dirs.into_iter().rev() {
        let _ = fs::remove_dir(p);
    }
    let shortcut_error = record.shortcut.as_ref()
        .and_then(|hash| shortcut::remove(hash, root).err());
    let _ = fs::remove_dir(root);
    let mut warning = root
        .exists()
        .then(|| "Additional or changed files have been kept.".to_owned());
    if let Err(error) = fs::remove_dir_all(&saved) {
        warning = Some(format!("Game removed. Backup cleanup failed: {error}. Files remain at {}", saved.display()));
    }
    if let Some(error) = shortcut_error {
        warning = Some(format!("Game removed. Shortcut cleanup failed: {error}. Additional files were retained."));
    }
    progress.send("Complete", 100, 0, 0);
    Ok(Outcome {
        version: record.version,
        path: record.root,
        warning,
    })
}
#[cfg(test)]
mod tests;
