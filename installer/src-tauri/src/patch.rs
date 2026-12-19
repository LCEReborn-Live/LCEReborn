//! Reader for tools/partial_update.py's LCEUPD1 package format.
use crate::{archive, file_hash, Job};
use anyhow::{ensure, Context, Result};
use serde::Deserialize;
use std::{collections::BTreeMap, fs::{self, File}, io::{Read, Write}, path::Path};

#[derive(Debug, Deserialize)]
pub struct Fingerprint {
    pub bytes: u64,
    pub sha256: String,
    #[serde(default)]
    pub executable: bool,
}
#[derive(Debug, Deserialize)]
pub struct Manifest {
    pub schema: u32,
    pub version: String,
    pub build: String,
    pub platform: String,
    pub architecture: String,
    pub files: BTreeMap<String, Fingerprint>,
}

pub fn managed(name: &str) -> Result<()> {
    archive::relative(name)?;
    let first = name.split('/').next().unwrap_or_default().to_ascii_lowercase();
    ensure!(!matches!(first.as_str(), "saves" | "worlds" | "profiles" | "logs" |
        "crash-reports" | "screenshots" | "shaderpacks" | "resourcepacks" |
        "texturepacks" | "accounts" | "settings" | "options.txt" |
        "launcher_profiles.json" | "launcher.ini" | "launcher-instance.lock" | "lce-install.json")
        && !first.starts_with("unins") && !first.starts_with(".lce-"),
        "Personal path in game manifest: {name}");
    Ok(())
}

pub fn manifest(raw: &[u8]) -> Result<Manifest> {
    ensure!(raw.len() <= 16 * 1024 * 1024, "Manifest exceeds size limit");
    let result: Manifest = serde_json::from_slice(raw)?;
    ensure!(result.schema == 1 && !result.version.is_empty() && !result.build.is_empty(),
        "Invalid install manifest");
    ensure!(matches!((result.platform.as_str(), result.architecture.as_str()),
        ("windows", "x64") | ("linux", "x64") | ("linux", "arm64")), "Unsupported manifest platform");
    let mut paths = BTreeMap::new();
    for (name, fp) in &result.files {
        managed(name)?;
        ensure!(crate::update_path::hash(&fp.sha256) && fp.bytes <= 16 * 1024 * 1024 * 1024,
            "Invalid file fingerprint");
        let mut prefix = String::new();
        for part in name.split('/') {
            if !prefix.is_empty() { prefix.push('/'); }
            prefix.push_str(part);
            if let Some(existing) = paths.insert(prefix.to_lowercase(), prefix.clone()) {
                ensure!(existing == prefix, "Case collision in manifest");
            }
            ensure!(prefix == *name || !result.files.contains_key(&prefix), "File/directory collision");
        }
    }
    let required: &[&str] = if result.platform == "windows" {
        &["LCERebornLauncher.exe", "LCERebornUpdateHelper.exe", "LCEReborn.exe", "Qt6Core.dll"]
    } else { &["LCERebornLauncher", "LCEReborn"] };
    for name in required {
        let fp = result.files.get(*name).context("Required program missing from manifest")?;
        ensure!(result.platform != "linux" || fp.executable, "Program is not executable");
    }
    Ok(result)
}

#[derive(Deserialize)]
struct Header {
    base: String,
    target: String,
    write: Vec<String>,
    remove: Vec<String>,
}

fn number(input: &mut impl Read) -> Result<usize> {
    let mut raw = [0; 4];
    input.read_exact(&mut raw)?;
    Ok(u32::from_be_bytes(raw) as usize)
}

/// Decode against the independently verified target manifest, avoiding another
/// base64 dependency and requiring byte-for-byte header target agreement.
fn base64(raw: &[u8]) -> String {
    const TABLE: &[u8] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut out = String::new();
    for chunk in raw.chunks(3) {
        let a = chunk[0] as usize;
        let b = chunk.get(1).copied().unwrap_or(0) as usize;
        let c = chunk.get(2).copied().unwrap_or(0) as usize;
        out.push(TABLE[a >> 2] as char);
        out.push(TABLE[((a & 3) << 4) | (b >> 4)] as char);
        out.push(if chunk.len() > 1 { TABLE[((b & 15) << 2) | (c >> 6)] as char } else { '=' });
        out.push(if chunk.len() > 2 { TABLE[c & 63] as char } else { '=' });
    }
    out
}

pub fn extract(input: &mut impl Read, base: &str, target_raw: &[u8],
    output: &Path, job: &Job) -> Result<Vec<String>> {
    let target = manifest(target_raw)?;
    let mut magic = [0; 8];
    input.read_exact(&mut magic)?;
    ensure!(&magic == b"LCEUPD1\n", "Unknown patch format");
    let size = number(input)?;
    ensure!(size <= 16 * 1024 * 1024, "Patch header exceeds size limit");
    let mut raw = vec![0; size];
    input.read_exact(&mut raw)?;
    let header: Header = serde_json::from_slice(&raw)?;
    ensure!(header.base == base && header.target == base64(target_raw), "Patch manifest mismatch");
    let mut names = std::collections::BTreeSet::new();
    for name in header.write.iter().chain(&header.remove) {
        managed(name)?;
        ensure!(names.insert(name.to_lowercase()), "Duplicate patch operation");
    }
    for name in &header.remove {
        ensure!(!target.files.contains_key(name), "Patch removes a target file");
    }
    for name in &header.write {
        job.check()?;
        let expected = target.files.get(name).context("Patch writes an unmanaged file")?;
        let path = output.join(archive::relative(name)?);
        fs::create_dir_all(path.parent().context("Missing file parent")?)?;
        let mut file = File::create_new(&path)?;
        let mut written = 0;
        while written < expected.bytes {
            job.check()?;
            let size = number(input)?;
            ensure!(size > 0 && size <= 2 * 1024 * 1024, "Invalid compressed block size");
            let mut block = vec![0; size];
            input.read_exact(&mut block)?;
            let mut decoder = flate2::read::ZlibDecoder::new(block.as_slice());
            let mut plain = Vec::new();
            (&mut decoder).take(1024 * 1024 + 1).read_to_end(&mut plain)?;
            ensure!(!plain.is_empty() && plain.len() <= 1024 * 1024
                && decoder.total_in() == size as u64, "Invalid patch block");
            written += plain.len() as u64;
            ensure!(written <= expected.bytes, "Patch file exceeds declared size");
            file.write_all(&plain)?;
        }
        file.sync_all()?;
        ensure!(file_hash(&path)? == expected.sha256, "Patch file SHA-256 mismatch");
        #[cfg(unix)] {
            use std::os::unix::fs::PermissionsExt;
            file.set_permissions(fs::Permissions::from_mode(if expected.executable { 0o755 } else { 0o644 }))?;
        }
    }
    ensure!(input.read(&mut [0])? == 0, "Trailing patch data");
    Ok(header.remove)
}
