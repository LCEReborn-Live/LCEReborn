use crate::{release::Package, Job, Progress};
use anyhow::{ensure, Context, Result};
use flate2::read::GzDecoder;
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::{
    cell::Cell,
    fs::{self, File},
    io::{BufReader, Read, Seek, SeekFrom, Write},
    path::{Path, PathBuf},
};

const MAX_FILES: usize = 150_000;
const MAX_BYTES: u64 = 16 * 1024 * 1024 * 1024;

#[derive(Serialize, Deserialize, Debug)]
pub struct Entry {
    #[serde(default)]
    pub executable: bool,
    pub path: String,
    pub digest: String,
    pub size: u64,
}

pub fn relative(name: &str) -> Result<PathBuf> {
    ensure!(
        !name.is_empty()
            && name.len() <= 4096
            && !name.contains(['\\', ':'])
            && !name.chars().any(char::is_control),
        "Invalid filename in package."
    );
    for part in name.split('/') {
        ensure!(
            !part.is_empty()
                && !part.ends_with(['.', ' '])
                && !part.contains(['*', '?', '"', '<', '>', '|']),
            "Unsafe package path: {name}"
        );
        let stem = part
            .split('.')
            .next()
            .unwrap()
            .trim_end()
            .to_ascii_uppercase();
        ensure!(
            !matches!(
                stem.as_str(),
                "NUL" | "PRN" | "CON" | "AUX" | "CONIN$" | "CONOUT$"
            ) && !((stem.starts_with("COM") || stem.starts_with("LPT"))
                && stem.chars().skip(3).count() == 1
                && stem.chars().last().is_some_and(|c| c.is_numeric())),
            "Reserved filename: {name}"
        );
    }
    Ok(PathBuf::from(name))
}
pub(crate) fn set_exec(file: &File, exec: bool) -> Result<()> {
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        file.set_permissions(fs::Permissions::from_mode(if exec { 0o755 } else { 0o644 }))?;
    }
    #[cfg(not(unix))]
    let _ = (file, exec);
    Ok(())
}
struct Output<'a> {
    root: &'a Path,
    job: &'a Job,
    files: Vec<Entry>,
    total: u64,
    count: usize,
}
impl Output<'_> {
    fn entry(
        &mut self,
        name: &str,
        directory: bool,
        executable: bool,
        size: u64,
        reader: &mut impl Read,
        mut update: impl FnMut(u64),
    ) -> Result<()> {
        self.job.check()?;
        self.count += 1;
        ensure!(
            self.count <= MAX_FILES && size <= MAX_BYTES - self.total,
            "Package exceeds installation limits."
        );
        let path = self.root.join(relative(name)?);
        if directory {
            ensure!(size == 0, "Directory has data.");
            fs::create_dir_all(path)?;
            return Ok(());
        }
        fs::create_dir_all(path.parent().context("No parent directory")?)?;
        let mut dest = File::create_new(&path).with_context(|| format!("Cannot create {name}"))?;
        let mut buf = [0u8; 64 * 1024];
        let mut hash = Sha256::new();
        let mut written = 0;
        loop {
            self.job.check()?;
            let n = reader.read(&mut buf)?;
            if n == 0 {
                break;
            }
            written += n as u64;
            ensure!(written <= size, "Unexpected file size.");
            dest.write_all(&buf[..n])?;
            hash.update(&buf[..n]);
            update(self.total + written);
        }
        ensure!(written == size, "Truncated file in download.");
        set_exec(&dest, executable)?;
        self.files.push(Entry {
            executable,
            path: name.to_owned(),
            digest: format!("{:x}", hash.finalize()),
            size,
        });
        self.total += size;
        Ok(())
    }
}
struct Count<'a> {
    reader: &'a mut File,
    pos: &'a Cell<u64>,
}
impl Read for Count<'_> {
    fn read(&mut self, buf: &mut [u8]) -> std::io::Result<usize> {
        let n = self.reader.read(buf)?;
        self.pos.set(self.pos.get() + n as u64);
        Ok(n)
    }
}

pub fn unpack(
    file: &mut File,
    dest: &Path,
    pkg: Package,
    job: &Job,
    progress: &mut Progress<'_>,
) -> Result<Vec<Entry>> {
    file.seek(SeekFrom::Start(0))?;
    let mut out = Output {
        root: dest,
        job,
        total: 0,
        files: vec![],
        count: 0,
    };
    let mut update = |done: u64, total: u64| {
        progress.send(
            "Extracting files",
            69 + (done.min(total) * 29 / total.max(1)) as u8,
            done,
            total,
        )
    };
    update(0, 0);
    if matches!(pkg, Package::Linux | Package::LinuxArm) {
        let total = file.metadata()?.len();
        let pos = Cell::new(0);
        let mut tar = tar::Archive::new(GzDecoder::new(Count {
            reader: file,
            pos: &pos,
        }));
        for record in tar.entries()? {
            let mut entry = record?;
            let kind = entry.header().entry_type();
            ensure!(
                kind.is_dir() || kind.is_file(),
                "Unexpected archive entry type."
            );
            let path = entry.path()?.into_owned();
            let raw = path
                .to_str()
                .context("Non-UTF-8 package filename")?
                .trim_end_matches('/');
            if raw == "LCEReborn" && kind.is_dir() {
                continue;
            }
            let name = raw
                .strip_prefix("LCEReborn/")
                .context("Unexpected Linux archive structure")?;
            out.entry(
                name,
                kind.is_dir(),
                entry.header().mode()? & 0o111 != 0,
                entry.size(),
                &mut entry,
                |_| update(pos.get(), total),
            )?;
        }
        let mut decoder = tar.into_inner();
        let mut tail = [0; 8192];
        while decoder.read(&mut tail)? != 0 {
            job.check()?;
        }
    } else {
        let mut zip = zip::ZipArchive::new(BufReader::new(file))?;
        ensure!(zip.len() <= MAX_FILES, "Too many files in package.");
        let mut total = 0u64;
        for i in 0..zip.len() {
            job.check()?;
            let size = zip.by_index_raw(i)?.size();
            ensure!(size <= MAX_BYTES - total, "Package is too large.");
            total += size;
        }
        for i in 0..zip.len() {
            let mut entry = zip.by_index(i)?;
            let mode = entry.unix_mode().unwrap_or(0);
            ensure!(
                matches!(mode & 0o170000, 0 | 0o100000 | 0o040000) && !entry.is_symlink(),
                "Unsupported ZIP entry type."
            );
            let name = entry.name().trim_end_matches('/').to_owned();
            let exec = mode & 0o111 != 0 || name == pkg.launcher();
            out.entry(
                &name,
                entry.is_dir(),
                exec,
                entry.size(),
                &mut entry,
                |done| update(done, total),
            )?;
        }
    }
    ensure!(
        out.files
            .iter()
            .any(|f| f.path == pkg.launcher() && f.size > 0),
        "The package is missing its launcher."
    );
    Ok(out.files)
}
