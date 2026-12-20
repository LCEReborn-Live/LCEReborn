#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]
#![allow(non_snake_case)]

use lcereborn_setup::{self as setup, Action, Info, Job, Outcome, Progress, Update};
use std::{
    path::PathBuf,
    sync::{
        atomic::{AtomicBool, Ordering},
        Arc, Mutex,
    },
};
use tauri::{ipc::Channel, Manager, State, WindowEvent};

#[derive(Default)]
struct Session {
    selected: Mutex<Option<PathBuf>>,
    job: Arc<Job>,
    close_requested: AtomicBool,
}
impl Session {
    fn path(&self) -> Result<PathBuf, String> {
        match self
            .selected
            .lock()
            .map_err(|_| "Folder chooser unavailable")?
            .clone()
        {
            Some(p) => Ok(p),
            None => setup::default_root().map_err(message),
        }
    }
}
fn message(err: anyhow::Error) -> String {
    format!("{err:#}")
}
#[tauri::command]
fn settings(state: State<'_, Session>) -> Result<Info, String> {
    setup::info(&state.path()?).map_err(message)
}
#[tauri::command]
async fn choose_folder(state: State<'_, Session>) -> Result<Info, String> {
    if state.job.active() {
        return Err("An operation is already running.".into());
    }
    let picked = rfd::AsyncFileDialog::new()
        .set_title("Choose a folder for LCEReborn Live")
        .pick_folder()
        .await;
    if let Some(folder) = picked {
        let path = setup::chosen_root(folder.path());
        *state
            .selected
            .lock()
            .map_err(|_| "Folder chooser unavailable")? = Some(path);
    }
    settings(state)
}
#[tauri::command]
fn cancel(state: State<'_, Session>) -> bool {
    state.job.cancel()
}
#[tauri::command]
fn finish(window: tauri::Window) -> Result<(), String> {
    window.close().map_err(|e| e.to_string())
}
#[tauri::command]
async fn run_setup(
    window: tauri::Window,
    state: State<'_, Session>,
    action: Action,
    expected_version: Option<String>,
    expected_path: PathBuf,
    shortcut: bool,
    on_progress: Channel<Update>,
) -> Result<Option<Outcome>, String> {
    let root = if matches!(action, Action::Install | Action::InstallNightly) {
        state.path()?
    } else {
        expected_path
    };
    let job = state.job.clone();
    // Mark the job active before scheduling work, including time in the queue.
    let guard = state.job.begin().map_err(message)?;
    let result = tauri::async_runtime::spawn_blocking(move || {
        let mut send = |data: Update| {
            let _ = on_progress.send(data);
        };
        let mut progress = Progress::new(&mut send);
        let result = setup::run(
            action,
            &root,
            expected_version.as_deref(),
            shortcut,
            &job,
            &mut progress,
        );
        if job.cancelled() {
            Err("Cancelled".to_owned())
        } else {
            result.map_err(message)
        }
    })
    .await;
    // Temporary files are gone and any non-interruptible commit is complete.
    drop(guard);
    if state.close_requested.swap(false, Ordering::SeqCst) {
        finish(window)?;
    }
    result.map_err(|e| e.to_string())?
}
fn main() {
    tauri::Builder::default()
        .manage(Session::default())
        .setup(|app| {
            if let Some(window) = app.get_webview_window("main") {
                window.set_icon(tauri::include_image!("icons/icon.png"))?;
            }
            Ok(())
        })
        .on_window_event(|window, event| {
            if let WindowEvent::CloseRequested { api, .. } = event {
                let state = window.state::<Session>();
                state.close_requested.store(true, Ordering::SeqCst);
                if state.job.active() {
                    api.prevent_close();
                    state.job.cancel();
                }
            }
        })
        .invoke_handler(tauri::generate_handler![
            settings,
            choose_folder,
            run_setup,
            cancel,
            finish
        ])
        .run(tauri::generate_context!())
        .expect("Failed to start LCEReborn Setup");
}
