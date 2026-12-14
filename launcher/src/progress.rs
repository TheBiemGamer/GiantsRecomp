use std::io::Write;
use std::sync::atomic::{AtomicBool, AtomicI32, Ordering};
use std::sync::{Arc, Mutex};

#[derive(Clone, Debug, Default)]
pub struct Snapshot {
    pub fraction: f32,
    pub status: String,
    pub log: Vec<String>,
    pub finished: Option<Result<(), String>>,
}

/// Shared state of one long job (import, download, build). The UI polls it; the worker writes it.
#[derive(Clone, Default)]
pub struct Progress {
    inner: Arc<Mutex<Snapshot>>,
    cancel: Arc<AtomicBool>,
    log_file: Arc<Mutex<Option<std::fs::File>>>,
}

const MAX_LOG_LINES: usize = 400;

/// Set by Ctrl-C or SIGTERM in headless mode; stops every job like the Stop button.
static STOP_ALL: AtomicBool = AtomicBool::new(false);

/// Process group of the running build tool (0 when none), for the window's signal handler.
pub static BUILD_PGID: AtomicI32 = AtomicI32::new(0);

/// Window mode: Ctrl-C and SIGTERM kill the running build's process group, then end the launcher as usual.
#[cfg(unix)]
pub fn kill_build_on_signals() {
    extern "C" fn on_signal(sig: libc::c_int) {
        let pg = BUILD_PGID.load(Ordering::Relaxed);
        unsafe {
            if pg > 0 {
                libc::kill(-pg, libc::SIGKILL);
            }
            libc::signal(sig, libc::SIG_DFL);
            libc::raise(sig);
        }
    }
    let handler = on_signal as extern "C" fn(libc::c_int) as libc::sighandler_t;
    unsafe {
        libc::signal(libc::SIGINT, handler);
        libc::signal(libc::SIGTERM, handler);
    }
}

/// Headless mode: Ctrl-C and SIGTERM stop the running job, and run_logged takes its build tools down with it.
#[cfg(unix)]
pub fn stop_on_signals() {
    extern "C" fn on_signal(_: libc::c_int) {
        STOP_ALL.store(true, Ordering::Relaxed);
    }
    let handler = on_signal as extern "C" fn(libc::c_int) as libc::sighandler_t;
    unsafe {
        libc::signal(libc::SIGINT, handler);
        libc::signal(libc::SIGTERM, handler);
    }
}

impl Progress {
    pub fn new() -> Progress {
        Progress::default()
    }

    pub fn with_log_file(path: &std::path::Path) -> Progress {
        let p = Progress::new();
        if let Some(dir) = path.parent() {
            let _ = std::fs::create_dir_all(dir);
        }
        *p.log_file.lock().unwrap() = std::fs::OpenOptions::new().create(true).append(true).open(path).ok();
        p
    }

    pub fn set(&self, fraction: f32, status: impl Into<String>) {
        let mut s = self.inner.lock().unwrap();
        s.fraction = fraction.clamp(0.0, 1.0);
        s.status = status.into();
    }

    pub fn fraction(&self, fraction: f32) {
        self.inner.lock().unwrap().fraction = fraction.clamp(0.0, 1.0);
    }

    pub fn log(&self, line: impl Into<String>) {
        let line = line.into();
        if let Some(f) = self.log_file.lock().unwrap().as_mut() {
            let _ = writeln!(f, "{line}");
        }
        if std::env::var_os("GIANTSRECOMP_LAUNCHER_ECHO").is_some() {
            eprintln!("{line}");
        }
        let mut s = self.inner.lock().unwrap();
        s.log.push(line);
        if s.log.len() > MAX_LOG_LINES {
            let extra = s.log.len() - MAX_LOG_LINES;
            s.log.drain(..extra);
        }
    }

    pub fn finish(&self, result: Result<(), String>) {
        if let Err(e) = &result {
            self.log(format!("Error: {e}"));
        }
        self.inner.lock().unwrap().finished = Some(result);
    }

    pub fn snapshot(&self) -> Snapshot {
        self.inner.lock().unwrap().clone()
    }

    pub fn cancel(&self) {
        self.cancel.store(true, Ordering::Relaxed);
    }

    pub fn cancelled(&self) -> bool {
        self.cancel.load(Ordering::Relaxed) || STOP_ALL.load(Ordering::Relaxed)
    }

    pub fn check_cancel(&self) -> Result<(), String> {
        if self.cancelled() { Err("Stopped.".into()) } else { Ok(()) }
    }
}
