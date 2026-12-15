use std::path::Path;

#[derive(Clone, Debug)]
pub struct Item {
    pub name: &'static str,
    pub ok: bool,
    pub detail: String,
}

/// Space the steps still to come need, in GB: game files, build tools, one build tree, one version.
pub fn needed_gb(game_imported: bool, toolchain_ready: bool, disc_size: u64) -> u64 {
    let game = if game_imported { 0 } else { disc_size.div_ceil(1 << 30).max(8) };
    let tools = if toolchain_ready { 0 } else { 3 };
    game + tools + 4
}

pub fn check_all(root: &Path, needed_gb: u64) -> Vec<Item> {
    let mut out = vec![cpu(), memory(), gpu()];
    out.push(disk(root, needed_gb));
    out
}

fn cpu() -> Item {
    #[cfg(target_arch = "x86_64")]
    let ok = std::arch::is_x86_feature_detected!("sse4.2")
        && std::arch::is_x86_feature_detected!("popcnt")
        && std::arch::is_x86_feature_detected!("ssse3")
        && std::arch::is_x86_feature_detected!("cmpxchg16b");
    #[cfg(not(target_arch = "x86_64"))]
    let ok = false;
    let threads = std::thread::available_parallelism().map(|n| n.get()).unwrap_or(0);
    Item {
        name: "Processor",
        ok,
        detail: if ok {
            format!("x86-64-v2, {threads} threads")
        } else {
            "Needs an x86-64-v2 processor (SSE4.2, POPCNT): most PCs since 2009".into()
        },
    }
}

pub fn ram_gb() -> Option<u64> {
    #[cfg(target_os = "linux")]
    {
        let text = std::fs::read_to_string("/proc/meminfo").ok()?;
        let kb: u64 = text.lines().find(|l| l.starts_with("MemTotal:"))?.split_whitespace().nth(1)?.parse().ok()?;
        Some((kb + (1 << 19)) >> 20)
    }
    #[cfg(windows)]
    unsafe {
        use windows_sys::Win32::System::SystemInformation::{GlobalMemoryStatusEx, MEMORYSTATUSEX};
        let mut m: MEMORYSTATUSEX = std::mem::zeroed();
        m.dwLength = std::mem::size_of::<MEMORYSTATUSEX>() as u32;
        if GlobalMemoryStatusEx(&mut m) == 0 {
            return None;
        }
        Some((m.ullTotalPhys + (1 << 29)) >> 30)
    }
    #[cfg(not(any(target_os = "linux", windows)))]
    None
}

fn memory() -> Item {
    match ram_gb() {
        Some(gb) => Item { name: "Memory", ok: gb >= 8, detail: if gb >= 8 { format!("{gb} GB") } else { format!("{gb} GB; the build needs 8 GB") } },
        None => Item { name: "Memory", ok: true, detail: "Could not read the amount of memory".into() },
    }
}

fn gpu() -> Item {
    #[cfg(target_os = "linux")]
    {
        let mut drivers = vec![];
        for dir in ["/usr/share/vulkan/icd.d", "/etc/vulkan/icd.d", "/usr/local/share/vulkan/icd.d"] {
            if let Ok(rd) = std::fs::read_dir(dir) {
                for e in rd.flatten() {
                    let n = e.file_name().to_string_lossy().trim_end_matches(".json").to_string();
                    let n = n.split('.').next().unwrap_or(&n).trim_end_matches("_icd").to_string();
                    if !drivers.contains(&n) && n != "lvp" {
                        drivers.push(n);
                    }
                }
            }
        }
        let ok = !drivers.is_empty();
        Item {
            name: "Graphics",
            ok,
            detail: if ok { format!("Vulkan driver: {}", drivers.join(", ")) } else { "No Vulkan driver found. Install your GPU's Vulkan driver (Mesa or NVIDIA).".into() },
        }
    }
    #[cfg(windows)]
    {
        let sys = std::env::var("SystemRoot").unwrap_or_else(|_| "C:\\Windows".into());
        let ok = Path::new(&sys).join("System32").join("vulkan-1.dll").is_file();
        Item { name: "Graphics", ok, detail: if ok { "Vulkan runtime found".into() } else { "No Vulkan runtime (vulkan-1.dll). Update your GPU driver.".into() } }
    }
    #[cfg(not(any(target_os = "linux", windows)))]
    Item { name: "Graphics", ok: false, detail: "Unsupported system".into() }
}

pub fn free_bytes(path: &Path) -> Option<u64> {
    let mut p = path.to_path_buf();
    while !p.exists() {
        p = p.parent()?.to_path_buf();
    }
    #[cfg(unix)]
    unsafe {
        use std::os::unix::ffi::OsStrExt;
        let c = std::ffi::CString::new(p.as_os_str().as_bytes()).ok()?;
        let mut s: libc::statvfs = std::mem::zeroed();
        if libc::statvfs(c.as_ptr(), &mut s) != 0 {
            return None;
        }
        Some(s.f_bavail as u64 * s.f_frsize as u64)
    }
    #[cfg(windows)]
    unsafe {
        use std::os::windows::ffi::OsStrExt;
        use windows_sys::Win32::Storage::FileSystem::GetDiskFreeSpaceExW;
        let w: Vec<u16> = p.as_os_str().encode_wide().chain([0]).collect();
        let mut free = 0u64;
        if GetDiskFreeSpaceExW(w.as_ptr(), &mut free, std::ptr::null_mut(), std::ptr::null_mut()) == 0 {
            return None;
        }
        Some(free)
    }
}

fn disk(root: &Path, needed_gb: u64) -> Item {
    match free_bytes(root) {
        Some(b) => {
            let gb = b >> 30;
            Item {
                name: "Disk space",
                ok: gb >= needed_gb,
                detail: if gb >= needed_gb { format!("{gb} GB free, {needed_gb} GB needed") } else { format!("{gb} GB free; {needed_gb} GB needed in {}", root.display()) },
            }
        }
        None => Item { name: "Disk space", ok: true, detail: "Could not read free space".into() },
    }
}

/// Compiles and links a tiny C++ program with the downloaded clang, which proves the system's C and
/// C++ headers and libraries are there (Linux uses the system's glibc and libstdc++; the SDK headers need
/// <expected>, so libstdc++ 12 or newer).
pub fn check_system_headers(tc: &crate::toolchain::Toolchain, scratch: &Path) -> Result<(), String> {
    std::fs::create_dir_all(scratch).map_err(|e| e.to_string())?;
    let src = scratch.join("probe.cpp");
    std::fs::write(&src, "#include <cstdio>\n#include <expected>\n#include <string>\n#include <thread>\nint main(){std::expected<std::string,int> s=\"ok\";std::puts(s->c_str());}\n")
        .map_err(|e| e.to_string())?;
    let out = scratch.join(if cfg!(windows) { "probe.exe" } else { "probe" });
    let mut cmd = std::process::Command::new(tc.clangxx());
    #[cfg(windows)]
    std::os::windows::process::CommandExt::creation_flags(&mut cmd, 0x0800_0000); // CREATE_NO_WINDOW
    let r = cmd
        .arg("-std=c++23")
        .arg("-fuse-ld=lld")
        .arg(&src)
        .arg("-o")
        .arg(&out)
        .output()
        .map_err(|e| format!("Could not run clang++: {e}"))?;
    if r.status.success() {
        return Ok(());
    }
    let err = String::from_utf8_lossy(&r.stderr);
    let hint = if cfg!(windows) {
        "Install Visual Studio Build Tools with \"Desktop development with C++\"."
    } else {
        "Install your system's C++ development files, GCC 12 or newer: Arch/SteamOS dev mode `gcc`, Debian/Ubuntu `g++` (Ubuntu 22.04: `g++-12`), Fedora `gcc-c++`."
    };
    Err(format!("The C++ compiler cannot build a test program. {hint}\n{}", err.lines().take(6).collect::<Vec<_>>().join("\n")))
}
