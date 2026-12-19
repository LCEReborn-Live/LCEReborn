//! Per-user Windows registration, sharing the former Inno Setup application ID.
use anyhow::Result;
use std::path::{Path, PathBuf};

#[cfg(windows)]
fn powershell(script: &str, root: &Path, version: &str) -> Result<String> {
    use anyhow::{ensure, Context};
    use std::process::{Command, Stdio};
    let shell = PathBuf::from(std::env::var_os("SystemRoot").context("SystemRoot missing")?)
        .join("System32/WindowsPowerShell/v1.0/powershell.exe");
    // -Command - parses stdin interactively; trailing compound statements can
    // remain unexecuted at EOF. Pass one complete script and fail explicitly.
    let script = format!("[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)\n$ErrorActionPreference = 'Stop'\ntry {{\n{script}\n}} catch {{ [Console]::Error.WriteLine($_.ToString()); exit 1 }}");
    let output = Command::new(shell).args(["-NoProfile", "-NonInteractive", "-Command", &script])
        .env("LCE_SETUP_ROOT", root).env("LCE_SETUP_VERSION", version)
        .stdin(Stdio::null()).output()?;
    ensure!(output.status.success(), "Windows registration failed: {}",
        String::from_utf8_lossy(&output.stderr));
    Ok(String::from_utf8(output.stdout)?.trim().to_owned())
}

pub fn discover() -> Result<Option<PathBuf>> {
    #[cfg(windows)] {
        let result = powershell(r#"
$ErrorActionPreference = 'Stop'
$key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{B69A9C88-3B13-43C7-AFEA-9B83D1F13E27}_is1'
if (Test-Path -LiteralPath $key) {
  $value = (Get-ItemProperty -LiteralPath $key).InstallLocation
  if ($value) { ConvertTo-Json -Compress -InputObject $value }
}
"#, Path::new(""), "")?;
        if !result.is_empty() { return Ok(Some(PathBuf::from(serde_json::from_str::<String>(&result)?))); }
    }
    Ok(None)
}

pub fn register(root: &Path, version: &str) -> Result<()> {
    #[cfg(windows)] {
        use anyhow::{ensure, Context};
        let config = super::receipt_path()?.parent().context("Missing setup config")?.to_owned();
        std::fs::create_dir_all(&config)?;
        let installed = config.join("LCEReborn-Setup.exe");
        let current = std::env::current_exe()?;
        if current != installed {
            if installed.exists() {
                ensure!(!super::link(&std::fs::symlink_metadata(&installed)?), "Unexpected setup executable link");
            }
            let mut staged = tempfile::NamedTempFile::new_in(&config)?;
            std::io::copy(&mut std::fs::File::open(&current)?, staged.as_file_mut())?;
            staged.as_file().sync_all()?;
            staged.persist(&installed).context("Could not save maintenance installer")?;
        }
        powershell(r#"
$ErrorActionPreference = 'Stop'
$key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{B69A9C88-3B13-43C7-AFEA-9B83D1F13E27}_is1'
$setup = Join-Path ([Environment]::GetFolderPath('ApplicationData')) 'xyz.lcereborn.live.setup\LCEReborn-Setup.exe'
New-Item -Path $key -Force | Out-Null
$values = @{
 DisplayName = 'LCEReborn Live'; DisplayVersion = $env:LCE_SETUP_VERSION
 Publisher = 'LCEReborn Live'; InstallLocation = $env:LCE_SETUP_ROOT
 DisplayIcon = (Join-Path $env:LCE_SETUP_ROOT 'LCERebornLauncher.exe')
 UninstallString = ('"' + $setup + '" --uninstall')
 URLInfoAbout = 'https://github.com/LCEReborn-Live/LCEReborn'
}
foreach ($name in $values.Keys) { New-ItemProperty -LiteralPath $key -Name $name -Value $values[$name] -PropertyType String -Force | Out-Null }
foreach ($name in @('NoModify', 'NoRepair')) { New-ItemProperty -LiteralPath $key -Name $name -Value 1 -PropertyType DWord -Force | Out-Null }
"#, root, version)?;
    }
    #[cfg(not(windows))]
    let _ = (root, version);
    Ok(())
}

pub fn remove(root: &Path) -> Result<()> {
    #[cfg(windows)]
    powershell(r#"
$ErrorActionPreference = 'Stop'
$key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{B69A9C88-3B13-43C7-AFEA-9B83D1F13E27}_is1'
if (Test-Path -LiteralPath $key) {
  if ((Get-ItemProperty -LiteralPath $key).InstallLocation -ne $env:LCE_SETUP_ROOT) { throw 'Registered installation differs' }
  Remove-Item -LiteralPath $key -Recurse
}
"#, root, "")?;
    #[cfg(not(windows))]
    let _ = root;
    Ok(())
}

#[cfg(all(test, windows))]
mod tests {
    use super::*;

    #[test]
    #[ignore = "writes per-user registration; run only on a disposable Actions runner"]
    fn windows_registration_roundtrip() -> Result<()> {
        anyhow::ensure!(std::env::var("GITHUB_ACTIONS").as_deref() == Ok("true"),
            "Requires a disposable GitHub Actions runner");
        anyhow::ensure!(discover()?.is_none(), "Existing registration must not be overwritten");
        let directory = tempfile::tempdir()?;
        let root = directory.path().join("LCEReborn Live");
        std::fs::create_dir(&root)?;
        register(&root, "v1.3.9")?;
        let result = (|| -> Result<()> {
            assert_eq!(discover()?, Some(root.clone()));
            let values = powershell(r#"
$ErrorActionPreference = 'Stop'
$key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{B69A9C88-3B13-43C7-AFEA-9B83D1F13E27}_is1'
$item = Get-ItemProperty -LiteralPath $key
@{ version = $item.DisplayVersion; command = $item.UninstallString; name = $item.DisplayName } | ConvertTo-Json -Compress
"#, &root, "")?;
            let values: serde_json::Value = serde_json::from_str(&values)?;
            assert_eq!(values["version"], "v1.3.9");
            assert_eq!(values["name"], "LCEReborn Live");
            assert!(values["command"].as_str().unwrap().ends_with("\" --uninstall"));
            register(&root, "v1.3.10")?;
            assert!(remove(&directory.path().join("other")).is_err());
            assert_eq!(discover()?, Some(root.clone()));
            Ok(())
        })();
        remove(&root)?;
        assert!(discover()?.is_none());
        result
    }
}
