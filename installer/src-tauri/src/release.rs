use crate::{Job, Progress};
use anyhow::{bail, ensure, Context, Result};
use reqwest::{redirect::Policy, Client};
use serde::Deserialize;
use sha2::{Digest, Sha256};
use std::{fs::File, io::Write, time::Duration};

const LATEST: &str = "https://api.github.com/repos/LCEReborn-Live/LCEReborn/releases/latest";
const BASE: &str = "https://github.com/LCEReborn-Live/LCEReborn/releases/download";
const MAX_DOWNLOAD: u64 = 8 * 1024 * 1024 * 1024;
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Package {
    Win,
    Linux,
    LinuxArm,
    Mac,
    MacArm,
}
impl Package {
    pub fn current() -> Result<Self> {
        Ok(match (std::env::consts::OS, std::env::consts::ARCH) {
            ("windows", "x86_64") => Self::Win,
            ("linux", "x86_64") => Self::Linux,
            ("linux", "aarch64") => Self::LinuxArm,
            ("macos", "x86_64") => Self::Mac,
            ("macos", "aarch64") => Self::MacArm,
            _ => bail!("There is no LCEReborn package for this platform."),
        })
    }
    pub fn launcher(self) -> &'static str {
        match self {
            Self::Win => "LCERebornLauncher.exe",
            Self::Linux | Self::LinuxArm => "LCERebornLauncher",
            Self::Mac | Self::MacArm => "LCEReborn.app/Contents/MacOS/LCERebornLauncher",
        }
    }
    fn name(self, v: &str) -> String {
        let base = "LCEReborn-Live";
        match self {
            Self::Win => format!("{base}-Portable-{v}.zip"),
            Self::Linux => format!("{base}-Linux-Portable-{v}.tar.gz"),
            Self::LinuxArm => format!("{base}-Linux-Portable-ARM64-{v}.tar.gz"),
            Self::Mac => format!("{base}-macOS-Portable-x64-{v}.zip"),
            Self::MacArm => format!("{base}-macOS-Portable-ARM64-{v}.zip"),
        }
    }
}
#[derive(Deserialize)]
struct Release {
    tag_name: String,
    assets: Vec<Asset>,
    draft: bool,
    prerelease: bool,
}
#[derive(Deserialize)]
struct Asset {
    name: String,
    browser_download_url: String,
    size: u64,
    digest: Option<String>,
}
#[derive(Debug)]
pub struct Download {
    pub tag: String,
    pub url: String,
    pub size: u64,
    pub hash: String,
}
fn stable_version(tag: &str) -> Result<semver::Version> {
    let v = semver::Version::parse(tag.strip_prefix('v').unwrap_or(tag))
        .with_context(|| format!("Unrecognized release version {tag}"))?;
    ensure!(v.pre.is_empty(), "Expected a stable release version.");
    Ok(v)
}

pub(crate) fn newer(candidate: &str, installed: &str) -> Result<bool> {
    Ok(stable_version(candidate)?
        .cmp_precedence(&stable_version(installed)?)
        .is_gt())
}

pub fn select(data: &[u8], pkg: Package) -> Result<Download> {
    let release: Release = serde_json::from_slice(data).context("Invalid GitHub release data")?;
    let tag = release.tag_name;
    stable_version(&tag)?;
    let version = tag.strip_prefix('v').unwrap_or(&tag);
    ensure!(
        !release.draft
            && !release.prerelease
            && !version.is_empty()
            && version.len() <= 80
            && version
                .bytes()
                .all(|x| x.is_ascii_alphanumeric() || b".-_".contains(&x)),
        "Expected a stable LCEReborn release."
    );
    let name = pkg.name(version);
    let asset = release
        .assets
        .into_iter()
        .find(|a| a.name == name)
        .with_context(|| {
            if matches!(pkg, Package::Mac | Package::MacArm) {
                format!("LCEReborn {tag} has no game package for this Mac yet. No files have been changed.")
            } else {
                format!("Release {tag} does not include {name}. No files have been installed.")
            }
        })?;
    let url = format!("{BASE}/{tag}/{name}");
    ensure!(asset.browser_download_url == url, "Unexpected package URL.");
    ensure!(
        (1..=MAX_DOWNLOAD).contains(&asset.size),
        "Invalid package size."
    );
    let hash = asset
        .digest
        .as_deref()
        .and_then(|d| d.strip_prefix("sha256:"))
        .filter(|s| s.len() == 64 && s.bytes().all(|b| b.is_ascii_hexdigit()))
        .context("GitHub did not supply a SHA-256 checksum for this package.")?
        .to_ascii_lowercase();
    Ok(Download {
        tag,
        url,
        size: asset.size,
        hash,
    })
}

fn client() -> Result<Client> {
    Ok(Client::builder()
        .https_only(true)
        .user_agent(concat!("LCEReborn-Setup/", env!("CARGO_PKG_VERSION")))
        .connect_timeout(Duration::from_secs(15))
        .read_timeout(Duration::from_secs(60))
        .redirect(Policy::custom(|attempt| {
            let url = attempt.url();
            if attempt.previous().len() < 6
                && url.scheme() == "https"
                && matches!(
                    url.host_str(),
                    Some(
                        "github.com"
                            | "api.github.com"
                            | "release-assets.githubusercontent.com"
                            | "objects.githubusercontent.com"
                            | "github-releases.githubusercontent.com"
                    )
                )
            {
                attempt.follow()
            } else {
                attempt.error("Unexpected release redirect")
            }
        }))
        .build()?)
}

async fn latest(http: &Client, pkg: Package) -> Result<Download> {
    let mut response = http
        .get(LATEST)
        .header("Accept", "application/vnd.github+json")
        .send()
        .await?
        .error_for_status()?;
    let mut data = Vec::new();
    while let Some(chunk) = response.chunk().await? {
        ensure!(
            data.len() + chunk.len() <= 2 * 1024 * 1024,
            "Release metadata is too large."
        );
        data.extend_from_slice(&chunk);
    }
    select(&data, pkg)
}

// A short periodic timeout on the pinned future allows Cancel to drop even a stalled GET.
fn interruptible<T>(job: &Job, task: impl std::future::Future<Output = Result<T>>) -> Result<T> {
    let runtime = tokio::runtime::Builder::new_current_thread()
        .enable_all()
        .build()?;
    runtime.block_on(async {
        let mut task = std::pin::pin!(task);
        loop {
            job.check()?;
            if let Ok(result) = tokio::time::timeout(Duration::from_millis(150), &mut task).await {
                return result;
            }
        }
    })
}
pub(crate) fn resolve(pkg: Package, job: &Job) -> Result<Download> {
    interruptible(job, async { latest(&client()?, pkg).await })
        .context("Could not select a stable release")
}
pub(crate) fn download(
    asset: &Download,
    file: &mut File,
    job: &Job,
    progress: &mut Progress<'_>,
) -> Result<()> {
    interruptible(job, async {
        let http = client()?;
        let mut body = http.get(&asset.url).send().await?.error_for_status()?;
        if let Some(length) = body.content_length() {
            ensure!(length == asset.size, "Unexpected download length.");
        }
        let mut digest = Sha256::new();
        let mut bytes = 0u64;
        progress.send("Downloading game files", 1, 0, asset.size);
        while let Some(chunk) = body.chunk().await? {
            job.check()?;
            bytes += chunk.len() as u64;
            ensure!(bytes <= asset.size, "Download exceeds expected size.");
            file.write_all(&chunk)
                .context("Cannot write package. Check available space")?;
            digest.update(&chunk);
            progress.send(
                "Downloading game files",
                1 + (bytes * 66 / asset.size) as u8,
                bytes,
                asset.size,
            );
        }
        progress.send("Verifying SHA-256", 68, 0, 0);
        verify(asset, bytes, &format!("{:x}", digest.finalize()))?;
        file.flush()?;
        Ok(())
    })
    .map_err(|e| {
        e.downcast::<reqwest::Error>()
            .map(|e| anyhow::Error::new(e.without_url()).context("GitHub download failed"))
            .unwrap_or_else(|e| e)
    })
}
fn verify(asset: &Download, bytes: u64, hash: &str) -> Result<()> {
    ensure!(
        bytes == asset.size && hash == asset.hash,
        "The download failed SHA-256 or size verification. Please retry."
    );
    Ok(())
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn actual_release_shape() {
        let meta = include_bytes!("../tests/release.json");
        for pkg in [Package::Win, Package::Linux, Package::LinuxArm] {
            let d = select(meta, pkg).unwrap();
            assert!(d.url.contains("Portable"));
            assert!(verify(&d, d.size, &d.hash).is_ok());
            assert!(verify(&d, d.size, "bad").is_err());
            assert!(verify(&d, d.size - 1, &d.hash).is_err());
        }
        for mac in [Package::Mac, Package::MacArm] {
            let error = select(meta, mac).unwrap_err();
            assert!(error.to_string().contains("no game package for this Mac"));
            let package = mac.name("1.3.9");
            let future = String::from_utf8_lossy(meta)
                .replace("LCEReborn-Live-Portable-1.3.9.zip", &package);
            assert!(select(future.as_bytes(), mac)
                .unwrap()
                .url
                .ends_with(&package));
        }
        let meta = String::from_utf8_lossy(meta);
        for change in [
            meta.replace("github.com", "example.org"),
            meta.replace("sha256:", "sha1:"),
            meta.replace("1.3.9", "../bad"),
        ] {
            assert!(select(change.as_bytes(), Package::Win).is_err());
        }
    }
    #[test]
    #[ignore = "requires access to api.github.com"]
    fn live_stable_metadata() {
        interruptible(&Job::default(), async {
            let http = client()?;
            for p in [Package::Win, Package::Linux, Package::LinuxArm] {
                let d = latest(&http, p).await?;
                println!("{} {}", d.url, d.size);
            }
            Ok(())
        })
        .unwrap();
    }
}
