use std::path::{Path, PathBuf};

/// Every folder the launcher owns. One root, so uninstall removes one tree.
#[derive(Clone, Debug)]
pub struct Paths {
    pub root: PathBuf,
    pub portable: bool,
}

impl Paths {
    pub fn detect() -> Paths {
        if let Ok(root) = std::env::var("GIANTSRECOMP_LAUNCHER_ROOT") {
            return Paths { root: PathBuf::from(root), portable: false };
        }
        if let Some(dir) = launcher_dir() {
            if dir.join("portable.txt").exists() {
                return Paths { root: dir.join("GiantsRecomp-data"), portable: true };
            }
        }
        #[cfg(windows)]
        let root = dirs::data_local_dir().unwrap_or_else(|| PathBuf::from(".")).join("GiantsRecomp");
        #[cfg(not(windows))]
        let root = dirs::data_dir().unwrap_or_else(|| PathBuf::from(".")).join("giantsrecomp-launcher");
        Paths { root, portable: false }
    }

    pub fn config(&self) -> PathBuf { self.root.join("launcher.toml") }
    pub fn game(&self) -> PathBuf { self.root.join("data").join("game") }
    pub fn profiles(&self) -> PathBuf { self.root.join("data").join("profiles") }
    pub fn profile(&self, name: &str) -> PathBuf { self.profiles().join(name) }
    pub fn profile_backups(&self) -> PathBuf { self.root.join("data").join("profile-backups") }
    pub fn versions(&self) -> PathBuf { self.root.join("data").join("versions") }
    pub fn version(&self, v: &str) -> PathBuf { self.versions().join(v) }
    pub fn music(&self) -> PathBuf { self.root.join("data").join("music") }
    pub fn cache(&self) -> PathBuf { self.root.join("cache") }
    pub fn toolchains(&self) -> PathBuf { self.cache().join("toolchain") }
    pub fn downloads(&self) -> PathBuf { self.cache().join("downloads") }
    pub fn build(&self, v: &str) -> PathBuf { self.cache().join("build").join(v) }
    pub fn save_backups(&self) -> PathBuf { self.root.join("save-backups") }
    pub fn logs(&self) -> PathBuf { self.root.join("logs") }

    pub fn ensure(&self) -> std::io::Result<()> {
        for d in [self.game(), self.profiles(), self.profile_backups(), self.versions(), self.cache(), self.save_backups(), self.logs()] {
            std::fs::create_dir_all(d)?;
        }
        Ok(())
    }
}

/// Folder that holds the launcher. Inside an AppImage that is the folder of the .AppImage file.
pub fn launcher_dir() -> Option<PathBuf> {
    if let Ok(appimage) = std::env::var("APPIMAGE") {
        return Path::new(&appimage).parent().map(Path::to_path_buf);
    }
    std::env::current_exe().ok()?.parent().map(Path::to_path_buf)
}

/// The launcher file a menu entry should start: the .AppImage itself, not its mounted copy.
pub fn launcher_file() -> Option<PathBuf> {
    if let Ok(appimage) = std::env::var("APPIMAGE") {
        return Some(PathBuf::from(appimage));
    }
    std::env::current_exe().ok()
}

/// Copies a tree. Uses a reflink or hard copy per file; symlinks are copied as links on Unix.
pub fn copy_tree(from: &Path, to: &Path) -> std::io::Result<()> {
    std::fs::create_dir_all(to)?;
    for e in std::fs::read_dir(from)? {
        let e = e?;
        let ft = e.file_type()?;
        let dst = to.join(e.file_name());
        if ft.is_dir() {
            copy_tree(&e.path(), &dst)?;
        } else if ft.is_symlink() {
            #[cfg(unix)]
            {
                let target = std::fs::read_link(e.path())?;
                let _ = std::fs::remove_file(&dst);
                std::os::unix::fs::symlink(target, &dst)?;
            }
            #[cfg(not(unix))]
            std::fs::copy(e.path(), &dst).map(|_| ())?;
        } else {
            std::fs::copy(e.path(), &dst)?;
        }
    }
    Ok(())
}
