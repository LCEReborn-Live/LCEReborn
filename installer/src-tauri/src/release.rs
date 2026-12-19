use crate::{Job, Progress};
use anyhow::{bail, ensure, Context, Result};
use reqwest::{redirect::Policy, Client};
use serde::Deserialize;
use sha2::{Digest, Sha256};
use std::{fs::File, io::Write, time::Duration};

const API: &str = "https://api.github.com/repos/LCEReborn-Live/LCEReborn/releases";
pub(crate) const METADATA_LIMIT: usize = 16 * 1024 * 1024;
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
pub(crate) struct Release {
    pub tag_name: String,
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
fn version(tag: &str, nightly: bool) -> Result<semver::Version> {
    let v = semver::Version::parse(tag.strip_prefix('v').unwrap_or(tag))
        .with_context(|| format!("Unrecognized release version {tag}"))?;
    ensure!(
        tag.len() <= 80
            && v.build.is_empty()
            && if nightly {
                v.pre.as_str().starts_with("nightly.")
            } else {
                v.pre.is_empty()
            },
        "Unexpected release channel."
    );
    Ok(v)
}

pub(crate) fn newer(candidate: &str, installed: &str) -> Result<bool> {
    let nightly = installed.contains("-nightly.");
    Ok(version(candidate, nightly)?
        .cmp_precedence(&version(installed, nightly)?)
        .is_gt())
}

impl Release {
    pub(crate) fn channel_matches(&self, nightly: bool) -> bool {
        self.valid(nightly).is_ok()
    }
    fn valid(&self, nightly: bool) -> Result<semver::Version> {
        ensure!(
            !self.draft && self.prerelease == nightly,
            "Unexpected release channel."
        );
        version(&self.tag_name, nightly)
    }
    pub(crate) fn asset(&self, name: &str) -> Result<Option<Download>> {
        let tag = &self.tag_name;
        let Some(asset) = self.assets.iter().find(|a| a.name == name) else {
            return Ok(None);
        };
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
        Ok(Some(Download {
            tag: tag.clone(),
            url,
            size: asset.size,
            hash,
        }))
    }
    fn portable(&self, pkg: Package) -> Result<Download> {
        let tag = &self.tag_name;
        let name = pkg.name(tag.strip_prefix('v').unwrap_or(tag));
        self.asset(&name)?.with_context(|| {
            if matches!(pkg,Package::Mac|Package::MacArm) {
                format!("LCEReborn {tag} has no game package for this Mac yet. No files have been changed.")
            } else {
                format!("Release {tag} does not include {name}. No files have been installed.")
            }
        })
    }
}

pub fn select(data: &[u8], pkg: Package) -> Result<Download> {
    let release: Release = serde_json::from_slice(data).context("Invalid GitHub release data")?;
    release.valid(false)?;
    release.portable(pkg)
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

async fn read_small(mut response: reqwest::Response, limit: usize) -> Result<Vec<u8>> {
    response.error_for_status_ref()?;
    let mut data = Vec::new();
    while let Some(chunk) = response.chunk().await? {
        ensure!(
            data.len() + chunk.len() <= limit,
            "Release metadata is too large."
        );
        data.extend_from_slice(&chunk);
    }
    Ok(data)
}

pub(crate) fn target(job: &Job, nightly: bool) -> Result<Release> {
    interruptible(job, async {
        let http = client()?;
        if !nightly {
            let data = read_small(
                http.get(format!("{API}/latest")).send().await?,
                METADATA_LIMIT,
            )
            .await?;
            let release: Release = serde_json::from_slice(&data)?;
            if !matches!(
                release.tag_name.as_str(),
                "update-manifests" | "game-assets"
            ) {
                release.valid(false)?;
                return Ok(release);
            }
        }
        let data = read_small(
            http.get(format!("{API}?per_page=50")).send().await?,
            METADATA_LIMIT,
        )
        .await?;
        let releases: Vec<Release> = serde_json::from_slice(&data)?;
        releases
            .into_iter()
            .filter_map(|r| r.valid(nightly).ok().map(|v| (v, r)))
            .max_by_key(|(v, _)| v.clone())
            .map(|(_, r)| r)
            .context("No published release found for this channel.")
    })
    .context("Could not check for releases")
}

pub(crate) fn manifest_release(job: &Job) -> Result<Option<Release>> {
    interruptible(job, async {
        let response = client()?
            .get(format!("{API}/tags/update-manifests"))
            .send()
            .await?;
        if response.status() == reqwest::StatusCode::NOT_FOUND {
            return Ok(None);
        }
        let release: Release =
            serde_json::from_slice(&read_small(response, METADATA_LIMIT).await?)?;
        ensure!(
            !release.draft && release.tag_name == "update-manifests",
            "Unexpected manifest tag."
        );
        Ok(Some(release))
    })
}

pub(crate) fn history(job: &Job, nightly: bool) -> Result<Vec<Release>> {
    interruptible(job, async {
        let http = client()?;
        let mut result = Vec::new();
        for page in 1..=100 {
            let data = read_small(http.get(format!("{API}?per_page=100&page={page}"))
                .send().await?, METADATA_LIMIT).await?;
            let releases: Vec<Release> = serde_json::from_slice(&data)?;
            let last = releases.len() < 100;
            result.extend(releases.into_iter().filter(|r| r.channel_matches(nightly)));
            if last { return Ok(result); }
        }
        bail!("Release history exceeds supported limit")
    })
}

pub(crate) fn metadata(asset: &Download, job: &Job) -> Result<Vec<u8>> {
    ensure!(
        asset.size <= METADATA_LIMIT as u64,
        "Manifest is too large."
    );
    interruptible(job, async {
        let data = read_small(client()?.get(&asset.url).send().await?, asset.size as usize).await?;
        verify(
            asset,
            data.len() as u64,
            &format!("{:x}", Sha256::digest(&data)),
        )?;
        Ok(data)
    })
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
pub(crate) fn resolve(pkg: Package, job: &Job, nightly: bool) -> Result<Download> {
    target(job, nightly)?.portable(pkg)
}
pub(crate) fn download(
    asset: &Download,
    file: &mut File,
    job: &Job,
    progress: &mut Progress<'_>,
) -> Result<()> {
    interruptible(job, async {
        let http = client()?;
        let label = if asset.url.ends_with(".lcepatch") {
            "Downloading changed files"
        } else {
            "Downloading game files"
        };
        let mut body = http.get(&asset.url).send().await?.error_for_status()?;
        if let Some(length) = body.content_length() {
            ensure!(length == asset.size, "Unexpected download length.");
        }
        let mut digest = Sha256::new();
        let mut bytes = 0u64;
        progress.send(label, 1, 0, asset.size);
        while let Some(chunk) = body.chunk().await? {
            job.check()?;
            bytes += chunk.len() as u64;
            ensure!(bytes <= asset.size, "Download exceeds expected size.");
            file.write_all(&chunk)
                .context("Cannot write package. Check available space")?;
            digest.update(&chunk);
            progress.send(
                label,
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
        let r = target(&Job::default(), false).unwrap();
        for p in [Package::Win, Package::Linux, Package::LinuxArm] {
            let d = r.portable(p).unwrap();
            println!("{} {}", d.url, d.size);
        }
    }
}
