//! Apply a verified package to an existing installation. Only the two
//! inventories participate in the diff, so unrelated user trees stay in place.
use super::{
    archive, file_hash, link, owned_file, valid_root, Entry, Job, Outcome, Progress, Receipt,
};
use anyhow::{bail, ensure, Context, Result};
use std::{
    collections::BTreeMap,
    fs,
    io::ErrorKind,
    path::{Path, PathBuf},
};
use tempfile::{Builder, NamedTempFile, TempPath};

// Never treat a link, special file, or a directory in the place of a regular
// file as a missing path that is safe to create.
fn exists(root: &Path, relative: &Path) -> Result<bool> {
    let mut path = root.to_owned();
    let mut parts = relative.components().peekable();
    while let Some(part) = parts.next() {
        path.push(part);
        let m = match fs::symlink_metadata(&path) {
            Err(err) if err.kind() == ErrorKind::NotFound => return Ok(false),
            other => other?,
        };
        ensure!(
            !link(&m)
                && if parts.peek().is_some() {
                    m.is_dir()
                } else {
                    m.is_file()
                },
            "Unexpected link or file type at {}",
            path.display()
        );
    }
    Ok(true)
}

struct Change<'a> {
    relative: PathBuf,
    previous: Option<&'a Entry>,
    next: Option<&'a Entry>,
}

fn plan<'a>(old: &'a Receipt, files: &'a [Entry], job: &Job) -> Result<Vec<Change<'a>>> {
    let mut paths = BTreeMap::new();
    for e in &old.files {
        ensure!(
            paths
                .insert(archive::relative(&e.path)?, (Some(e), None))
                .is_none(),
            "Duplicate receipt entry."
        );
    }
    for e in files {
        let pair = paths.entry(archive::relative(&e.path)?).or_default();
        ensure!(pair.1.replace(e).is_none(), "Duplicate package entry.");
    }
    let mut changes = Vec::new();
    for (relative, (previous, next)) in paths {
        job.check()?;
        let present = exists(&old.root, &relative)?;
        if present {
            let before = previous.with_context(|| {
                format!(
                    "A personal file uses a new game path. Move it before updating.\n{}",
                    relative.display()
                )
            })?;
            if let Some(after) = next {
                if before.digest == after.digest
                    && before.size == after.size
                    && before.executable == after.executable
                {
                    // Do not touch a locally customized copy of an unchanged asset.
                    continue;
                }
            }
            let digest = file_hash(&old.root.join(&relative))?;
            if before.digest != digest {
                match next {
                    None => continue, // Obsolete, but now user-owned.
                    Some(after) if after.digest == digest => continue,
                    Some(_) => bail!("A modified file conflicts with the update. Move it to a safe location and retry.\n{}", relative.display()),
                }
            }
        } else if next.is_none() {
            continue;
        }
        changes.push(Change {
            relative,
            previous: if present { previous } else { None },
            next,
        });
    }
    Ok(changes)
}

enum Undo<'a> {
    Restore(PathBuf),
    Remove(&'a Entry),
    Directory(PathBuf),
}

fn rollback(root: &Path, saved: &Path, undo: Vec<Undo<'_>>) -> Result<()> {
    let mut first = None;
    for step in undo.into_iter().rev() {
        let result = (|| -> Result<()> {
            match step {
                Undo::Remove(entry) => {
                    let path =
                        owned_file(root, entry)?.context("New file changed during update")?;
                    fs::remove_file(path)?;
                }
                Undo::Restore(rel) => {
                    ensure!(!exists(root, &rel)?, "Restore target is occupied.");
                    fs::rename(saved.join(&rel), root.join(rel))?;
                }
                Undo::Directory(path) => {
                    let _ = fs::remove_dir(path);
                }
            }
            Ok(())
        })();
        if let Err(e) = result {
            first.get_or_insert(e);
        }
    }
    first.map_or(Ok(()), Err)
}

pub(super) fn apply(
    receipt: &Path,
    old: Receipt,
    stage: &Path,
    files: Vec<Entry>,
    version: String,
    job: &Job,
    progress: &mut Progress<'_>,
) -> Result<Outcome> {
    let root = &old.root;
    valid_root(root)?;
    ensure!(root.is_dir(), "The installation folder is missing.");
    progress.send("Checking installed files", 98, 0, 0);
    let record = Receipt {
        version: version.clone(),
        root: root.clone(),
        schema: 1,
        files,
        shortcut: old.shortcut.clone(),
    };
    let changes = plan(&old, &record.files, job)?;
    let mut pending =
        NamedTempFile::new_in(receipt.parent().context("Missing configuration path")?)?;
    serde_json::to_writer(pending.as_file_mut(), &record)?;
    pending.as_file().sync_all()?;
    let backup = Builder::new()
        .prefix(".lce-rollback-")
        .tempdir_in(root.parent().unwrap())?;
    let mut undo = Vec::new();
    job.commit()?;
    // From here on, closing Setup waits for publication or rollback. Keep backups
    // outside the disposable download folder, even if a restore itself fails.
    let saved = backup.keep();
    let write = (|| -> Result<()> {
        progress.send("Applying update", 99, 0, changes.len() as u64);
        for change in &changes {
            let rel = &change.relative;
            let dest = root.join(rel);
            ensure!(
                exists(root, rel)? == change.previous.is_some(),
                "Files changed while updating. Please retry."
            );
            if let Some(before) = change.previous {
                let copy = saved.join(rel);
                fs::create_dir_all(copy.parent().unwrap())?;
                fs::rename(&dest, &copy).context("Close LCEReborn and retry the update")?;
                undo.push(Undo::Restore(rel.clone()));
                ensure!(
                    owned_file(&saved, before)?.is_some(),
                    "A file changed while updating. Please retry."
                );
            }
            if let Some(next) = change.next {
                let mut parent = root.clone();
                for part in rel.parent().unwrap().components() {
                    parent.push(part);
                    match fs::create_dir(&parent) {
                        Ok(()) => undo.push(Undo::Directory(parent.clone())),
                        Err(e) if e.kind() == ErrorKind::AlreadyExists => {
                            let m = fs::symlink_metadata(&parent)?;
                            ensure!(m.is_dir() && !link(&m), "Unexpected installation path");
                        }
                        Err(e) => return Err(e.into()),
                    }
                }
                TempPath::try_from_path(stage.join("payload").join(rel))?
                    .persist_noclobber(&dest)
                    .with_context(|| format!("Could not publish {}", rel.display()))?;
                undo.push(Undo::Remove(next));
            }
        }
        pending
            .persist(receipt)
            .context("Cannot save the updated installation record")?;
        Ok(())
    })();
    if let Err(e) = write {
        if let Err(restore) = rollback(root, &saved, undo) {
            bail!(
                "{e:#}\nRestore incomplete ({restore:#}). Backups are in {}",
                saved.display()
            );
        }
        let _ = fs::remove_dir_all(saved);
        return Err(e.context("Update rolled back"));
    }
    let warning = fs::remove_dir_all(&saved)
        .err()
        .map(|_| format!("Update complete. Old files remain in {}", saved.display()));
    progress.send("Complete", 100, 0, 0);
    Ok(Outcome {
        version,
        path: root.clone(),
        warning,
    })
}
