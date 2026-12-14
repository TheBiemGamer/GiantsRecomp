//! Portal of Power access on Linux: the game opens the portal through libusb, so the user needs
//! write access to its USB node. One pkexec command installs the udev rule that grants it.

use std::path::{Path, PathBuf};

#[derive(Clone, Debug, PartialEq)]
pub enum State {
    NotPlugged,
    /// No portal, but the rule is in place.
    SetUp,
    NeedsAccess,
    Ready,
    /// The password prompt is open.
    Working,
    Failed(String),
}

pub const RULE: &str = include_str!("../../packaging/linux/70-skylanders-portal.rules");
pub const RULE_PATH: &str = "/etc/udev/rules.d/70-skylanders-portal.rules";
const IDS: [(&str, &str); 2] = [("1430", "0150"), ("1430", "1f17")];

/// Runs as root through pkexec. A fixed string: no player input goes into it. The rule comes on stdin.
pub const SCRIPT: &str = "umask 022 && f=/etc/udev/rules.d/70-skylanders-portal.rules && cat > \"$f.new\" && mv -f \"$f.new\" \"$f\" && udevadm control --reload && udevadm trigger --action=change --subsystem-match=usb --subsystem-match=hidraw && udevadm settle --timeout=10";

/// The device node of the first plugged-in portal, from a sysfs folder such as /sys/bus/usb/devices.
pub fn find_node(sys: &Path) -> Option<PathBuf> {
    for e in std::fs::read_dir(sys).ok()?.flatten() {
        let read = |f: &str| std::fs::read_to_string(e.path().join(f)).map(|s| s.trim().to_string()).unwrap_or_default();
        let (vendor, product) = (read("idVendor"), read("idProduct"));
        if IDS.iter().any(|(v, p)| *v == vendor && *p == product) {
            let (bus, dev) = (read("busnum").parse::<u32>().ok()?, read("devnum").parse::<u32>().ok()?);
            return Some(PathBuf::from(format!("/dev/bus/usb/{bus:03}/{dev:03}")));
        }
    }
    None
}

fn writable(node: &Path) -> bool {
    #[cfg(unix)]
    {
        use std::os::unix::ffi::OsStrExt;
        let Ok(c) = std::ffi::CString::new(node.as_os_str().as_bytes()) else { return false };
        // SAFETY: c is a valid NUL-terminated path.
        unsafe { libc::access(c.as_ptr(), libc::R_OK | libc::W_OK) == 0 }
    }
    #[cfg(not(unix))]
    {
        let _ = node;
        true
    }
}

fn rule_installed() -> bool {
    std::fs::read_to_string(RULE_PATH).is_ok_and(|t| t == RULE)
}

pub fn detect() -> State {
    match find_node(Path::new("/sys/bus/usb/devices")) {
        Some(node) if writable(&node) => State::Ready,
        Some(_) => State::NeedsAccess,
        None if rule_installed() => State::SetUp,
        None => State::NotPlugged,
    }
}

/// Installs the rule with one password prompt. On failure the rule is left in `cache` for the manual commands.
pub fn allow(cache: &Path) -> Result<(), String> {
    use std::io::Write;
    let fallback = |why: String| {
        let _ = std::fs::create_dir_all(cache);
        let _ = std::fs::write(cache.join("70-skylanders-portal.rules"), RULE);
        Err(why)
    };
    let child = std::process::Command::new("pkexec")
        .args(["/bin/sh", "-c", SCRIPT])
        .stdin(std::process::Stdio::piped())
        .stdout(std::process::Stdio::null())
        .stderr(std::process::Stdio::piped())
        .spawn();
    let mut child = match child {
        Ok(c) => c,
        Err(_) => return fallback("pkexec is not installed, so the launcher can't ask for your password.".into()),
    };
    let _ = child.stdin.take().map(|mut s| s.write_all(RULE.as_bytes()));
    let out = match child.wait_with_output() {
        Ok(o) => o,
        Err(e) => return fallback(format!("pkexec failed: {e}")),
    };
    match out.status.code() {
        Some(0) => {
            if matches!(detect(), State::NeedsAccess) {
                return fallback("The rule is installed, but the portal is still locked. Unplug it and plug it back in.".into());
            }
            Ok(())
        }
        Some(126) => fallback("The password window was closed.".into()),
        Some(127) => fallback("The password window did not open, or the password was wrong. No polkit agent may be running.".into()),
        _ => fallback(format!("Installing the rule failed: {}", String::from_utf8_lossy(&out.stderr).trim())),
    }
}

/// Commands that do the same as `allow` by hand.
pub fn manual_commands(cache: &Path) -> String {
    format!(
        "cd '{}'\nsudo install -m 0644 70-skylanders-portal.rules /etc/udev/rules.d/\nsudo udevadm control --reload\nsudo udevadm trigger --action=change --subsystem-match=usb --subsystem-match=hidraw",
        cache.display()
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    fn device(sys: &Path, name: &str, vendor: &str, product: &str, bus: &str, dev: &str) {
        let d = sys.join(name);
        std::fs::create_dir_all(&d).unwrap();
        for (f, v) in [("idVendor", vendor), ("idProduct", product), ("busnum", bus), ("devnum", dev)] {
            std::fs::write(d.join(f), format!("{v}\n")).unwrap();
        }
    }

    #[test]
    fn finds_portal_node() {
        let sys = std::env::temp_dir().join(format!("portal-sys-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&sys);
        device(&sys, "1-2", "046d", "c52b", "1", "4");
        assert_eq!(find_node(&sys), None);
        device(&sys, "3-1", "1430", "1f17", "3", "12");
        assert_eq!(find_node(&sys), Some(PathBuf::from("/dev/bus/usb/003/012")));
        let _ = std::fs::remove_dir_all(&sys);
    }

    /// Runs the root script against a temporary folder instead of /etc, with udevadm stubbed out.
    #[cfg(unix)]
    #[test]
    fn script_writes_the_rule() {
        use std::io::Write;
        let dir = std::env::temp_dir().join(format!("portal-rules-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("70-skylanders-portal.rules"), "old").unwrap();
        let script = SCRIPT.replace("/etc/udev/rules.d", dir.to_str().unwrap()).replace("udevadm", "true");
        let mut child = std::process::Command::new("/bin/sh").args(["-c", &script]).stdin(std::process::Stdio::piped()).spawn().unwrap();
        child.stdin.take().unwrap().write_all(RULE.as_bytes()).unwrap();
        assert!(child.wait().unwrap().success());
        assert_eq!(std::fs::read_to_string(dir.join("70-skylanders-portal.rules")).unwrap(), RULE);
        assert!(!dir.join("70-skylanders-portal.rules.new").exists());
        let _ = std::fs::remove_dir_all(&dir);
    }
}
