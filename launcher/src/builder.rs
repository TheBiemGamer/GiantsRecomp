use crate::paths::Paths;
use crate::progress::Progress;
use crate::toolchain::Toolchain;
use std::io::{BufRead, BufReader};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

const EXE: &str = if cfg!(windows) { ".exe" } else { "" };

/// Builds one game version on this PC: unpack the kit, run codegen on the player's own default.xex,
/// compile and link, then move the result to data/versions/<version>/.
pub fn build_version(paths: &Paths, tc: &Toolchain, kit: &Path, version: &str, jobs: usize, progress: &Progress) -> Result<(), String> {
    let ws = paths.build(version);
    let _ = std::fs::remove_dir_all(&ws);
    progress.set(0.0, "Unpacking the build kit");
    progress.log(format!("Unpacking {} into {}", kit.display(), ws.display()));
    crate::net::unpack(kit, &ws, 1, &|_| true, progress)?;
    point_manifest_at_game(&ws.join("giantsrecomp_manifest.toml"), &paths.game())?;

    let bdir = ws.join("build");
    let mut configure = tool(tc, tc.cmake());
    configure.arg("-S").arg(&ws).arg("-B").arg(&bdir).args(["-G", "Ninja"]);
    configure.arg(format!("-DCMAKE_MAKE_PROGRAM={}", tc.ninja().display()));
    configure.arg(format!("-DCMAKE_C_COMPILER={}", tc.clang().display()));
    configure.arg(format!("-DCMAKE_CXX_COMPILER={}", tc.clangxx().display()));
    configure.args(["-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_LINKER_TYPE=LLD"]);
    configure.args(["-DCMAKE_C_FLAGS=-march=x86-64-v2", "-DCMAKE_CXX_FLAGS=-march=x86-64-v2"]);
    progress.set(0.02, "Recompiling default.xex (codegen)");
    run_logged(configure, progress, |_| None)?;

    progress.set(0.1, "Compiling");
    let mut build = tool(tc, tc.cmake());
    build.arg("--build").arg(&bdir).arg("-j").arg(jobs.to_string());
    run_logged(build, progress, |line| {
        // ninja prints "[done/total] description"
        let rest = line.strip_prefix('[')?;
        let (counts, _) = rest.split_once(']')?;
        let (done, total) = counts.split_once('/')?;
        let (d, t): (f32, f32) = (done.trim().parse().ok()?, total.trim().parse().ok()?);
        Some((0.1 + 0.88 * d / t.max(1.0), format!("Compiling {done}/{total}")))
    })?;

    progress.set(0.98, "Installing");
    let staged = paths.versions().join(format!("{version}.partial"));
    let _ = std::fs::remove_dir_all(&staged);
    std::fs::create_dir_all(&staged).map_err(|e| e.to_string())?;
    for e in std::fs::read_dir(&bdir).map_err(|e| e.to_string())?.flatten() {
        let name = e.file_name().to_string_lossy().to_string();
        let keep = name == format!("giantsrecompiled{EXE}")
            || name.ends_with(".so")
            || name.ends_with(".dll")
            || name == "data";
        if !keep {
            continue;
        }
        let to = staged.join(&name);
        if e.path().is_dir() {
            crate::paths::copy_tree(&e.path(), &to).map_err(|e| e.to_string())?;
        } else {
            std::fs::copy(e.path(), &to).map_err(|e| e.to_string())?;
        }
    }
    std::fs::copy(ws.join("giantsrecomp.toml.example"), staged.join("giantsrecomp.toml.example")).map_err(|e| e.to_string())?;
    if !staged.join(format!("giantsrecompiled{EXE}")).is_file() {
        return Err("The build finished without a game binary.".into());
    }
    let dest = paths.version(version);
    let _ = std::fs::remove_dir_all(&dest);
    std::fs::rename(&staged, &dest).map_err(|e| e.to_string())?;
    if std::env::var_os("GIANTSRECOMP_KEEP_BUILD").is_none() {
        let _ = std::fs::remove_dir_all(&ws);
    }
    progress.set(1.0, format!("Version {version} is ready"));
    Ok(())
}

/// The kit's manifest names rom/; codegen reads the game from the launcher's own copy instead.
fn point_manifest_at_game(manifest: &Path, game: &Path) -> Result<(), String> {
    let text = std::fs::read_to_string(manifest).map_err(|e| format!("{}: {e}", manifest.display()))?;
    let mut doc: toml_edit::DocumentMut = text.parse().map_err(|e| format!("{e}"))?;
    let g = game.to_string_lossy().replace('\\', "/");
    doc["project"]["game_root"] = toml_edit::value(g.clone());
    doc["entrypoint"]["file_path"] = toml_edit::value(format!("{g}/default.xex"));
    std::fs::write(manifest, doc.to_string()).map_err(|e| e.to_string())
}

fn tool(tc: &Toolchain, exe: PathBuf) -> Command {
    let mut cmd = low_priority(exe);
    let mut path: Vec<PathBuf> = tc.bin_dirs();
    if let Some(p) = std::env::var_os("PATH") {
        path.extend(std::env::split_paths(&p));
    }
    cmd.env("PATH", std::env::join_paths(path).unwrap());
    // Keep the player's own CMake package registry and environment out of the build.
    cmd.env_remove("CMAKE_PREFIX_PATH").env_remove("CC").env_remove("CXX").env_remove("CFLAGS").env_remove("CXXFLAGS");
    cmd
}

/// Children run below normal priority, so the desktop stays usable during the build.
fn low_priority(exe: PathBuf) -> Command {
    #[cfg(unix)]
    {
        if Path::new("/usr/bin/nice").exists() || Path::new("/bin/nice").exists() {
            let mut c = Command::new("nice");
            c.arg("-n").arg("10").arg(exe);
            return c;
        }
        Command::new(exe)
    }
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        let mut c = Command::new(exe);
        c.creation_flags(0x0000_4000 | 0x0800_0000); // BELOW_NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW
        c
    }
}

fn run_logged(mut cmd: Command, progress: &Progress, parse: impl Fn(&str) -> Option<(f32, String)>) -> Result<(), String> {
    progress.log(format!("> {cmd:?}"));
    // Own process group, so Stop reaches ninja and the compilers too, not only cmake.
    #[cfg(unix)]
    std::os::unix::process::CommandExt::process_group(&mut cmd, 0);
    let mut child = cmd
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|e| format!("Could not start {:?}: {e}", cmd.get_program()))?;
    crate::progress::BUILD_PGID.store(child.id() as i32, std::sync::atomic::Ordering::Relaxed);
    let (tx, rx) = std::sync::mpsc::channel::<(bool, String)>();
    let out = child.stdout.take().unwrap();
    let err = child.stderr.take().unwrap();
    let tx2 = tx.clone();
    std::thread::spawn(move || BufReader::new(out).lines().map_while(Result::ok).for_each(|l| drop(tx.send((true, l)))));
    std::thread::spawn(move || BufReader::new(err).lines().map_while(Result::ok).for_each(|l| drop(tx2.send((false, l)))));
    loop {
        match rx.recv_timeout(std::time::Duration::from_millis(200)) {
            Ok((is_out, line)) => {
                if let Some((f, status)) = parse(&line).filter(|_| is_out) {
                    progress.set(f, status);
                }
                progress.log(line);
            }
            Err(std::sync::mpsc::RecvTimeoutError::Timeout) => {}
            Err(std::sync::mpsc::RecvTimeoutError::Disconnected) => break,
        }
        if progress.cancelled() {
            kill_tree(&mut child);
            break;
        }
    }
    let status = child.wait().map_err(|e| e.to_string());
    crate::progress::BUILD_PGID.store(0, std::sync::atomic::Ordering::Relaxed);
    let status = status?;
    progress.check_cancel()?;
    if !status.success() {
        let name = cmd.get_args().find(|a| a.to_string_lossy().contains("cmake")).map(|a| a.to_owned()).unwrap_or(cmd.get_program().to_owned());
        return Err(format!("{} failed ({status}). The build log has the details.", std::path::Path::new(&name).file_name().unwrap_or_default().to_string_lossy()));
    }
    Ok(())
}

/// Stops the child and everything it started: SIGTERM to its group, then SIGKILL after a short wait.
fn kill_tree(child: &mut std::process::Child) {
    #[cfg(unix)]
    {
        let pg = -(child.id() as i32);
        unsafe { libc::kill(pg, libc::SIGTERM) };
        for _ in 0..30 {
            if matches!(child.try_wait(), Ok(Some(_))) {
                break;
            }
            std::thread::sleep(std::time::Duration::from_millis(100));
        }
        // Children can outlive the group leader, so the group always gets the SIGKILL.
        unsafe { libc::kill(pg, libc::SIGKILL) };
    }
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        // shortcut: taskkill /T walks the process tree; untested on Windows, a job object is the robust upgrade.
        let _ = Command::new("taskkill").args(["/T", "/F", "/PID", &child.id().to_string()]).creation_flags(0x0800_0000).status();
        let _ = child.kill();
    }
}

/// Parallel jobs: one core stays free, and each job gets about 2 GB of RAM.
pub fn default_jobs(ram_gb: u64) -> usize {
    let cpus = std::thread::available_parallelism().map(|n| n.get()).unwrap_or(2);
    let by_ram = (ram_gb / 2).max(1) as usize;
    cpus.saturating_sub(1).clamp(1, by_ram.max(1))
}
