use anyhow::{ensure, Context, Result};
use std::path::{Path, PathBuf};
pub fn location() -> Result<PathBuf> {
    let name = if cfg!(windows) {
        "LCEReborn Live.lnk"
    } else if cfg!(target_os = "macos") {
        "LCEReborn Live.app"
    } else {
        "LCEReborn Live.desktop"
    };
    Ok(dirs::desktop_dir()
        .context("Desktop unavailable")?
        .join(name))
}

pub fn create(exe: &Path) -> Result<Option<String>> {
    let dest = location()?;
    let desktop = dest.parent().context("Desktop unavailable")?;
    ensure!(desktop.is_dir(), "Desktop directory not found.");
    ensure!(
        std::fs::symlink_metadata(&dest).is_err(),
        "An existing desktop shortcut was kept."
    );
    #[cfg(target_os = "macos")]
    {
        std::os::unix::fs::symlink(exe.ancestors().nth(3).context("Missing app bundle")?, dest)?;
        Ok(Some("mac-app-link".to_owned()))
    }
    #[cfg(not(target_os = "macos"))]
    {
        let temp = tempfile::tempdir_in(desktop)?;
        let staged = temp.path().join(dest.file_name().unwrap());
        write_link(exe, &staged)?;
        let hash = super::file_hash(&staged)?;
        std::fs::hard_link(&staged, &dest).context("Could not publish desktop shortcut")?;
        Ok(Some(hash))
    }
}
#[cfg(target_os = "linux")]
fn write_link(exe: &Path, path: &Path) -> Result<()> {
    use std::os::unix::fs::PermissionsExt;
    let text = exe.to_str().context("Invalid desktop path")?;
    ensure!(
        !text.chars().any(char::is_control),
        "Invalid character in shortcut path"
    );
    let mut escaped = String::new();
    for c in text.chars() {
        if matches!(c, '"' | '\\' | '$' | '`') {
            escaped.push('\\');
        }
        if c == '%' {
            escaped.push('%');
        }
        escaped.push(c);
    }
    let exec = escaped.replace('\\', "\\\\");
    let cwd = exe
        .parent()
        .unwrap()
        .to_str()
        .unwrap()
        .replace('\\', "\\\\");
    std::fs::write(path,format!("[Desktop Entry]\nType=Application\nName=LCEReborn Live\nExec=\"{exec}\"\nPath={cwd}\nTerminal=false\nCategories=Game;\n"))?;
    std::fs::set_permissions(path, std::fs::Permissions::from_mode(0o755))?;
    Ok(())
}
#[cfg(windows)]
fn write_link(exe: &Path, path: &Path) -> Result<()> {
    use windows::{
        core::{Interface, HSTRING},
        Win32::{
            System::Com::{
                CoCreateInstance, CoInitializeEx, CoUninitialize, IPersistFile,
                CLSCTX_INPROC_SERVER, COINIT_APARTMENTTHREADED,
            },
            UI::Shell::{IShellLinkW, ShellLink},
        },
    };
    // Called on the installer worker. The matching apartment is released on all error paths.
    struct Apartment;
    impl Drop for Apartment {
        fn drop(&mut self) {
            unsafe { CoUninitialize() }
        }
    }
    unsafe {
        CoInitializeEx(None, COINIT_APARTMENTTHREADED).ok()?;
        let _apartment = Apartment;
        let link: IShellLinkW = CoCreateInstance(&ShellLink, None, CLSCTX_INPROC_SERVER)?;
        link.SetPath(&HSTRING::from(exe.as_os_str()))?;
        link.SetWorkingDirectory(&HSTRING::from(exe.parent().unwrap().as_os_str()))?;
        let persist: IPersistFile = link.cast()?;
        persist.Save(&HSTRING::from(path.as_os_str()), true)?;
    }
    Ok(())
}

pub fn remove(expected: &str, root: &Path) -> Result<()> {
    let path = location()?;
    #[cfg(target_os = "macos")]
    let ours = expected == "mac-app-link"
        && std::fs::read_link(&path).is_ok_and(|t| t == root.join("LCEReborn.app"));
    #[cfg(not(target_os = "macos"))]
    let ours = {
        let _ = root;
        std::fs::symlink_metadata(&path).is_ok_and(|m| m.is_file() && !super::link(&m))
            && super::file_hash(&path).is_ok_and(|v| v == expected)
    };
    if ours {
        std::fs::remove_file(path)?;
    }
    Ok(())
}
