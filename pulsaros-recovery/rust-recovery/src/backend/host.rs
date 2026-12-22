//! Host detection, privileged command execution, keyboard and battery.
use crate::backend::models::{AppType, BtrfsTarget, DiscoveredImage, EncryptedTarget, ExternalDrive, InstalledApp};
use regex::Regex;
use std::fs::{self, OpenOptions};
use std::io::{BufRead, BufReader, Write};
use std::path::Path;
use std::process::{Command, Stdio};
use std::thread;
#[allow(unused_imports)]
use super::*;

pub(crate) fn detect_system_base() -> String {
    if let Ok(content) = fs::read_to_string("/etc/os-release") {
        if content.contains("ID=debian") || content.contains("ID_LIKE=debian") || content.contains("ID=ubuntu") {
            return "debian".to_string();
        }
    }
    if Path::new("/run/media/pulsar_btrfs_pool/@/etc/debian_version").exists() {
        return "debian".to_string();
    }
    "arch".to_string()
}

pub(crate) fn detect_system_bootloader() -> String {
    if Path::new("/boot/efi/EFI/refind").exists() || Path::new("/boot/refind").exists() {
        return "refind".to_string();
    }
    if Path::new("/run/media/pulsar_btrfs_pool/@/boot/refind").exists() {
        return "refind".to_string();
    }
    "grub".to_string()
}

pub(crate) fn log_msg(msg: &str) {
    let log_path = "/tmp/pulsaros-recovery.log";
    if let Ok(mut f) = OpenOptions::new().create(true).append(true).open(log_path) {
        let _ = writeln!(f, "{}", msg);
    }
    println!("{}", msg);
}

pub(crate) fn is_root() -> bool {
    Command::new("id").arg("-u").output()
        .map(|o| String::from_utf8_lossy(&o.stdout).trim() == "0")
        .unwrap_or(false)
}

pub(crate) fn exec_cmd_stream<L>(cmd: &str, log: &L) -> Result<(), String>
where
    L: Fn(&str) + Send + Sync + 'static,
{
    log_msg(&format!("Running (as root): {}", cmd));
    log(&format!("$ {}", cmd));

    let mut child = if is_root() {
        Command::new("sh")
            .args(&["-c", cmd])
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .map_err(|e| format!("Failed to spawn '{}': {}", cmd, e))?
    } else {
        Command::new("sudo")
            .args(&["-n", "sh", "-c", cmd])
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .map_err(|e| format!("Failed to spawn '{}': {}", cmd, e))?
    };

    let stdout = child.stdout.take();
    let stderr = child.stderr.take();

    let (tx, rx) = std::sync::mpsc::channel::<String>();

    if let Some(out) = stdout {
        let tx_out = tx.clone();
        thread::spawn(move || {
            let reader = BufReader::new(out);
            for line in reader.lines().flatten() {
                let _ = tx_out.send(line);
            }
        });
    }

    if let Some(err) = stderr {
        let tx_err = tx.clone();
        thread::spawn(move || {
            let reader = BufReader::new(err);
            for line in reader.lines().flatten() {
                let _ = tx_err.send(line);
            }
        });
    }
    drop(tx);

    while let Ok(line) = rx.recv() {
        log_msg(&line);
        log(&line);
    }

    let status = child.wait().map_err(|e| format!("Failed to wait on '{}': {}", cmd, e))?;
    if !status.success() {
        let err_str = format!("Command '{}' failed with exit code: {:?}", cmd, status.code());
        log_msg(&format!("ERROR: {}", err_str));
        return Err(err_str);
    }
    Ok(())
}

pub(crate) fn exec_cmd(cmd: &str) -> Result<String, String> {
    log_msg(&format!("Running (as root): {}", cmd));
    let out = if is_root() {
        Command::new("sh")
            .args(&["-c", cmd])
            .output()
            .map_err(|e| format!("Failed to execute '{}': {}", cmd, e))?
    } else {
        Command::new("sudo")
            .args(&["-n", "sh", "-c", cmd])
            .output()
            .map_err(|e| format!("Failed to execute '{}': {}", cmd, e))?
    };

    let stdout = String::from_utf8_lossy(&out.stdout).to_string();
    let stderr = String::from_utf8_lossy(&out.stderr).to_string();

    if !out.status.success() {
        let err = format!("Command '{}' failed with code {:?}: {}", cmd, out.status.code(), stderr);
        log_msg(&format!("ERROR: {}", err));
        return Err(err);
    }
    Ok(stdout)
}

pub(crate) fn set_keyboard_layout(layout: &str) -> Result<(), String> {
    log_msg(&format!("Setting keyboard layout to: {}", layout));
    let _ = Command::new("setxkbmap").arg(layout).status();
    let _ = Command::new("sudo").args(&["-n", "localectl", "set-x11-keymap", layout]).status();
    let _ = Command::new("sudo").args(&["-n", "loadkeys", layout]).status();
    Ok(())
}

/// Reads the first detected battery from `/sys/class/power_supply/`.
/// Returns `Some((percentage, is_charging))` or `None` if no battery is present (e.g. desktop).
pub(crate) fn get_battery_info() -> Option<(u32, bool)> {
    let power_path = Path::new("/sys/class/power_supply");
    if !power_path.exists() {
        return None;
    }
    if let Ok(entries) = fs::read_dir(power_path) {
        for entry in entries.flatten() {
            let file_name = entry.file_name().to_string_lossy().to_string();
            if file_name.starts_with("BAT") {
                let cap_file = entry.path().join("capacity");
                let status_file = entry.path().join("status");
                if let Ok(cap_str) = fs::read_to_string(&cap_file) {
                    if let Ok(cap) = cap_str.trim().parse::<u32>() {
                        let is_charging = fs::read_to_string(&status_file)
                            .map(|s| s.trim() == "Charging")
                            .unwrap_or(false);
                        return Some((cap.min(100), is_charging));
                    }
                }
            }
        }
    }
    None
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_encrypted_target_structure() {
        let enc = EncryptedTarget {
            disk_path: "/dev/nvme0n1".to_string(),
            part_path: "/dev/nvme0n1p2".to_string(),
            label: "Encrypted Pulsar OS".to_string(),
            uuid: "test-luks-uuid-1234".to_string(),
            size: "500G".to_string(),
            is_unlocked: false,
            mapper_name: "pulsar_cryptroot".to_string(),
        };

        assert_eq!(enc.part_path, "/dev/nvme0n1p2");
        assert_eq!(enc.mapper_name, "pulsar_cryptroot");
        assert!(!enc.is_unlocked);
    }

    #[test]
    fn test_demo_mode_luks_unlock() {
        crate::backend::demo::set_demo_mode(true);

        // In demo mode, empty password should return Err and non-empty Ok
        let res_err = unlock_luks_partition("/dev/demo1", "", "pulsar_cryptroot");
        assert!(res_err.is_err());

        let res_ok = unlock_luks_partition("/dev/demo1", "ValidPassphrase123", "pulsar_cryptroot");
        assert!(res_ok.is_ok());
        assert_eq!(res_ok.unwrap(), "/dev/mapper/pulsar_cryptroot");

        crate::backend::demo::set_demo_mode(false);
    }

    #[test]
    fn test_set_keyboard_layout() {
        assert!(set_keyboard_layout("es").is_ok());
        assert!(set_keyboard_layout("us").is_ok());
    }

    #[test]
    fn test_installed_app_model() {
        let app = InstalledApp {
            id: "firefox".to_string(),
            name: "Firefox Web Browser".to_string(),
            version: "128.0".to_string(),
            description: "Fast, Private & Safe Web Browser".to_string(),
            app_type: AppType::Application,
            selected: true,
        };
        assert_eq!(app.id, "firefox");
        assert_eq!(app.app_type, AppType::Application);
        assert!(app.selected);
    }

    #[test]
    fn test_scan_installed_applications_mock() {
        let temp_dir = std::env::temp_dir().join("pulsar_test_mock_root");
        let pacman_dir = temp_dir.join("var/lib/pacman/local/firefox-128.0-1");
        let _ = fs::create_dir_all(&pacman_dir);

        let desc_content = "%NAME%\nfirefox\n\n%VERSION%\n128.0-1\n\n%DESC%\nStandalone web browser\n\n%REASON%\n0\n";
        let _ = fs::write(pacman_dir.join("desc"), desc_content);

        let apps = scan_installed_applications(&temp_dir.to_string_lossy());
        assert_eq!(apps.len(), 1);
        assert_eq!(apps[0].id, "firefox");
        assert_eq!(apps[0].app_type, AppType::Application);

        let _ = fs::remove_dir_all(&temp_dir);
    }

    #[test]
    fn test_scan_installed_applications_arch_default_reason() {
        let temp_dir = std::env::temp_dir().join("pulsar_test_mock_arch_default");
        let pacman_dir = temp_dir.join("var/lib/pacman/local/chrome-130.0-1");
        let _ = fs::create_dir_all(&pacman_dir);

        // Real ALPM desc file: no %REASON% tag when explicitly installed
        let desc_content = "%NAME%\nchrome\n\n%VERSION%\n130.0-1\n\n%DESC%\nWeb Browser\n";
        let _ = fs::write(pacman_dir.join("desc"), desc_content);

        let apps = scan_installed_applications(&temp_dir.to_string_lossy());
        assert_eq!(apps.len(), 1);
        assert_eq!(apps[0].id, "chrome");
        assert_eq!(apps[0].app_type, AppType::Application);

        let _ = fs::remove_dir_all(&temp_dir);
    }

    #[test]
    fn test_collect_installation_logs() {
        let logs = collect_installation_logs(None);
        assert!(!logs.is_empty());
        assert!(logs.contains("PULSAR OS — REGISTROS DE INSTALACIÓN Y RECUPERACIÓN"));
    }
}

