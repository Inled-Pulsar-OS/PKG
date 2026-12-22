//! Detection of the applications and drivers installed on the old system.
use crate::backend::models::{AppType, BtrfsTarget, DiscoveredImage, EncryptedTarget, ExternalDrive, InstalledApp};
use crate::backend::host::*;
use regex::Regex;
use std::fs::{self, OpenOptions};
use std::io::{BufRead, BufReader, Write};
use std::path::Path;
use std::process::{Command, Stdio};
use std::thread;
#[allow(unused_imports)]
use super::*;

pub(crate) fn scan_installed_applications(old_root: &str) -> Vec<InstalledApp> {
    let mut apps = Vec::new();
    let old_root_p = Path::new(old_root);
    if !old_root_p.exists() {
        return apps;
    }

    // 1. Arch Linux (pacman local database)
    let pacman_local = old_root_p.join("var/lib/pacman/local");
    if pacman_local.exists() {
        let mut base_pkgs = std::collections::HashSet::new();
        let base_list_p = old_root_p.join("etc/pulsaros-base.list");
        let has_base_list = base_list_p.exists();
        if has_base_list {
            if let Ok(content) = fs::read_to_string(&base_list_p) {
                for line in content.lines() {
                    let trimmed = line.trim();
                    if !trimmed.is_empty() && !trimmed.starts_with('#') {
                        base_pkgs.insert(trimmed.to_string());
                    }
                }
            }
        }

        if let Ok(entries) = fs::read_dir(&pacman_local) {
            for entry in entries.flatten() {
                let path = entry.path();
                let desc_file = path.join("desc");
                if desc_file.exists() {
                    if let Ok(content) = fs::read_to_string(&desc_file) {
                        let mut name = String::new();
                        let mut version = String::new();
                        let mut desc = String::new();
                        // In ALPM/pacman, explicitly installed packages omit %REASON% entirely,
                        // while dependency packages have %REASON%\n1\n. Default must be 0 (explicit).
                        let mut reason = 0;

                        let lines: Vec<&str> = content.lines().collect();
                        let mut i = 0;
                        while i < lines.len() {
                            match lines[i] {
                                "%NAME%" if i + 1 < lines.len() => name = lines[i + 1].to_string(),
                                "%VERSION%" if i + 1 < lines.len() => version = lines[i + 1].to_string(),
                                "%DESC%" if i + 1 < lines.len() => desc = lines[i + 1].to_string(),
                                "%REASON%" if i + 1 < lines.len() => {
                                    if let Ok(r) = lines[i + 1].parse::<u32>() {
                                        reason = r;
                                    }
                                }
                                _ => {}
                            }
                            i += 1;
                        }

                        if reason == 0 && !name.is_empty() {
                            let core_system = [
                                "base", "base-devel", "linux", "linux-firmware", "glibc", "systemd", "coreutils", "bash",
                                "pacman", "btrfs-progs", "e2fsprogs", "dosfstools", "shadow", "util-linux",
                                "grub", "refind", "sudo", "pulsaros-recovery", "filesystem", "archlinux-keyring",
                                "mkinitcpio", "pulsar-recovery-assistant", "udev", "procps-ng", "dhcpcd",
                                "iproute2", "dbus", "pam", "licenses", "pciutils", "usbutils", "which"
                            ];
                            if core_system.contains(&name.as_str()) {
                                continue;
                            }
                            if has_base_list && base_pkgs.contains(&name) {
                                continue;
                            }
                            if name.starts_with("pulsaros-") || name.starts_with("pulsar-") {
                                continue;
                            }

                            let is_driver = name.starts_with("nvidia")
                                || name.starts_with("broadcom")
                                || name.starts_with("rtl8")
                                || name.starts_with("xf86-video")
                                || name.starts_with("vulkan-")
                                || name.ends_with("-dkms")
                                || name.ends_with("-firmware")
                                || name.contains("ucode");

                            let mut has_desktop = old_root_p.join(format!("usr/share/applications/{}.desktop", name)).exists();
                            if !has_desktop {
                                let files_file = path.join("files");
                                if files_file.exists() {
                                    if let Ok(fc) = fs::read_to_string(&files_file) {
                                        if fc.contains("usr/share/applications/") {
                                            has_desktop = true;
                                        }
                                    }
                                } else if !has_base_list {
                                    has_desktop = true;
                                }
                            }

                            // If we have base.list, any non-base explicit package is a user app/driver.
                            // If we don't have base.list, require desktop entry or driver to avoid listing system libraries.
                            if has_base_list || has_desktop || is_driver {
                                let app_type = if is_driver {
                                    AppType::Driver
                                } else {
                                    AppType::Application
                                };

                                apps.push(InstalledApp {
                                    id: name.clone(),
                                    name,
                                    version,
                                    description: desc,
                                    app_type,
                                    selected: true,
                                });
                            }
                        }
                    }
                }
            }
        }
    }

    // 2. Debian / Ubuntu (dpkg status)
    let dpkg_status = old_root_p.join("var/lib/dpkg/status");
    if dpkg_status.exists() && apps.is_empty() {
        if let Ok(content) = fs::read_to_string(&dpkg_status) {
            let mut cur_pkg = String::new();
            let mut cur_ver = String::new();
            let mut cur_desc = String::new();
            let mut is_installed = false;

            for line in content.lines() {
                if line.is_empty() {
                    if is_installed && !cur_pkg.is_empty() {
                        let is_driver = cur_pkg.starts_with("nvidia")
                            || cur_pkg.starts_with("broadcom")
                            || cur_pkg.ends_with("-dkms")
                            || cur_pkg.starts_with("firmware-");

                        let has_desktop = old_root_p.join(format!("usr/share/applications/{}.desktop", cur_pkg)).exists();
                        if has_desktop || is_driver {
                            apps.push(InstalledApp {
                                id: cur_pkg.clone(),
                                name: cur_pkg.clone(),
                                version: cur_ver.clone(),
                                description: cur_desc.clone(),
                                app_type: if is_driver { AppType::Driver } else { AppType::Application },
                                selected: true,
                            });
                        }
                    }
                    cur_pkg.clear();
                    cur_ver.clear();
                    cur_desc.clear();
                    is_installed = false;
                } else if line.starts_with("Package: ") {
                    cur_pkg = line["Package: ".len()..].trim().to_string();
                } else if line.starts_with("Version: ") {
                    cur_ver = line["Version: ".len()..].trim().to_string();
                } else if line.starts_with("Description: ") {
                    cur_desc = line["Description: ".len()..].trim().to_string();
                } else if line.starts_with("Status: ") {
                    is_installed = line.contains("installed");
                }
            }
        }
    }

    // 3. Flatpaks
    let flatpak_dirs = [
        old_root_p.join("var/lib/flatpak/app"),
        Path::new("/tmp/pulsar_btrfs_pool/@home").to_path_buf(),
    ];
    for fdir in &flatpak_dirs {
        if fdir.exists() {
            if let Ok(entries) = fs::read_dir(fdir) {
                for entry in entries.flatten() {
                    let path = entry.path();
                    let name = path.file_name().and_then(|n| n.to_str()).unwrap_or_default().to_string();
                    if name.contains('.') && !apps.iter().any(|a| a.id == name) {
                        apps.push(InstalledApp {
                            id: name.clone(),
                            name: name.clone(),
                            version: "Flatpak".to_string(),
                            description: "Sandboxed Flatpak application".to_string(),
                            app_type: AppType::Flatpak,
                            selected: true,
                        });
                    }
                }
            }
        }
    }

    apps.sort_by(|a, b| {
        let type_ord_a = match a.app_type { AppType::Driver => 0, AppType::Application => 1, AppType::Flatpak => 2 };
        let type_ord_b = match b.app_type { AppType::Driver => 0, AppType::Application => 1, AppType::Flatpak => 2 };
        type_ord_a.cmp(&type_ord_b).then_with(|| a.name.to_lowercase().cmp(&b.name.to_lowercase()))
    });

    apps
}

