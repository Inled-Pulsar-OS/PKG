//! Btrfs/LUKS discovery, chroot mounting, external drives and file copy.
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

pub(crate) fn find_btrfs_targets() -> Vec<BtrfsTarget> {
    let mut targets = Vec::new();
    let cmd_res = if is_root() {
        Command::new("lsblk").args(&["-P", "-o", "NAME,LABEL,UUID,FSTYPE,SIZE,PKNAME,TYPE"]).output()
    } else {
        Command::new("sudo").args(&["-n", "lsblk", "-P", "-o", "NAME,LABEL,UUID,FSTYPE,SIZE,PKNAME,TYPE"]).output()
            .or_else(|_| Command::new("lsblk").args(&["-P", "-o", "NAME,LABEL,UUID,FSTYPE,SIZE,PKNAME,TYPE"]).output())
    };

    if let Ok(out) = cmd_res {
        let text = String::from_utf8_lossy(&out.stdout);
        for line in text.lines() {
            if line.contains("FSTYPE=\"crypto_LUKS\"") {
                continue;
            }
            if line.contains("FSTYPE=\"btrfs\"") || line.contains("PULSAR_OS") || line.contains("PulsarOS") {
                let get_val = |key: &str| -> String {
                    let re = Regex::new(&format!(r#"{}=\"([^\"]*)\""#, key)).unwrap();
                    re.captures(line).and_then(|c| c.get(1)).map(|m| m.as_str().to_string()).unwrap_or_default()
                };
                let name = get_val("NAME");
                if name.starts_with("loop") || name.starts_with("zram") {
                    continue;
                }
                let label = get_val("LABEL");
                let uuid = get_val("UUID");
                let size = get_val("SIZE");
                let pkname = get_val("PKNAME");

                let part_path = if Path::new(&format!("/dev/mapper/{}", name)).exists() {
                    format!("/dev/mapper/{}", name)
                } else if name.starts_with('/') {
                    name
                } else {
                    format!("/dev/{}", name)
                };

                let disk_path = if !pkname.is_empty() { format!("/dev/{}", pkname) } else { part_path.clone() };

                targets.push(BtrfsTarget {
                    _disk_path: disk_path,
                    part_path,
                    label: if label.is_empty() { "PULSAR_OS".to_string() } else { label },
                    uuid,
                    size,
                });
            }
        }
    }
    targets
}

pub(crate) fn find_encrypted_targets() -> Vec<EncryptedTarget> {
    let mut targets = Vec::new();
    let cmd_res = if is_root() {
        Command::new("lsblk").args(&["-P", "-o", "NAME,LABEL,UUID,FSTYPE,SIZE,PKNAME,TYPE"]).output()
    } else {
        Command::new("sudo").args(&["-n", "lsblk", "-P", "-o", "NAME,LABEL,UUID,FSTYPE,SIZE,PKNAME,TYPE"]).output()
            .or_else(|_| Command::new("lsblk").args(&["-P", "-o", "NAME,LABEL,UUID,FSTYPE,SIZE,PKNAME,TYPE"]).output())
    };

    if let Ok(out) = cmd_res {
        let text = String::from_utf8_lossy(&out.stdout);
        for line in text.lines() {
            if line.contains("FSTYPE=\"crypto_LUKS\"") {
                let get_val = |key: &str| -> String {
                    let re = Regex::new(&format!(r#"{}=\"([^\"]*)\""#, key)).unwrap();
                    re.captures(line).and_then(|c| c.get(1)).map(|m| m.as_str().to_string()).unwrap_or_default()
                };
                let name = get_val("NAME");
                let label = get_val("LABEL");
                let uuid = get_val("UUID");
                let size = get_val("SIZE");
                let pkname = get_val("PKNAME");

                let part_path = format!("/dev/{}", name);
                let disk_path = if !pkname.is_empty() { format!("/dev/{}", pkname) } else { part_path.clone() };

                // Check if already mapped/unlocked in /sys/class/block/{name}/holders
                let mut is_unlocked = false;
                let clean_name = name.replace('/', "_");
                let mut mapper_name = format!("pulsar_crypt_{}", clean_name);
                if let Ok(holders) = fs::read_dir(format!("/sys/class/block/{}/holders", name)) {
                    for h in holders.flatten() {
                        let hname = h.file_name().to_string_lossy().to_string();
                        if !hname.is_empty() {
                            is_unlocked = true;
                            mapper_name = hname;
                            break;
                        }
                    }
                }

                targets.push(EncryptedTarget {
                    disk_path,
                    part_path,
                    label: if label.is_empty() { "Encrypted Pulsar OS".to_string() } else { label },
                    uuid,
                    size,
                    is_unlocked,
                    mapper_name,
                });
            }
        }
    }
    targets
}

pub(crate) fn unlock_luks_partition(part_path: &str, passphrase: &str, mapper_name: &str) -> Result<String, String> {
    log_msg(&format!("Attempting to unlock LUKS partition: {} -> /dev/mapper/{}", part_path, mapper_name));
    
    if crate::backend::demo::is_demo_mode() {
        log_msg(&format!("[DEMO] Simulating LUKS unlock for: {} -> /dev/mapper/{}", part_path, mapper_name));
        if passphrase.is_empty() {
            return Err("Passphrase cannot be empty.".to_string());
        }
        return Ok(format!("/dev/mapper/{}", mapper_name));
    }

    // Check if mapper_name is already active
    if Path::new(&format!("/dev/mapper/{}", mapper_name)).exists() {
        let check_cmd = if is_root() {
            Command::new("cryptsetup").args(&["status", mapper_name]).output()
        } else {
            Command::new("sudo").args(&["-n", "cryptsetup", "status", mapper_name]).output()
        };
        if let Ok(st) = check_cmd {
            if st.status.success() {
                log_msg(&format!("Volume /dev/mapper/{} is already unlocked and active.", mapper_name));
                return Ok(format!("/dev/mapper/{}", mapper_name));
            }
        }
    }

    let mut cmd = if is_root() {
        let mut c = Command::new("cryptsetup");
        c.args(&["open", part_path, mapper_name, "-"]);
        c
    } else {
        let mut c = Command::new("sudo");
        c.args(&["-n", "cryptsetup", "open", part_path, mapper_name, "-"]);
        c
    };

    cmd.stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped());

    let mut child = cmd.spawn()
        .map_err(|e| format!("Failed to launch cryptsetup: {}", e))?;

    if let Some(mut stdin) = child.stdin.take() {
        let _ = stdin.write_all(passphrase.as_bytes());
        let _ = stdin.flush();
    }

    let out = child.wait_with_output().map_err(|e| format!("Failed waiting on cryptsetup: {}", e))?;
    if !out.status.success() {
        let stderr = String::from_utf8_lossy(&out.stderr);
        let err_msg = if stderr.contains("No key available") || stderr.contains("passphrase") || stderr.contains("key") {
            "Incorrect encryption passphrase. Please try again.".to_string()
        } else {
            format!("Could not unlock {}: {}", part_path, stderr.trim())
        };
        log_msg(&format!("ERROR unlocking LUKS: {}", err_msg));
        return Err(err_msg);
    }

    if is_root() {
        let _ = Command::new("udevadm").args(&["settle"]).status();
    } else {
        let _ = Command::new("sudo").args(&["-n", "udevadm", "settle"]).status();
    }

    let mapper_dev = format!("/dev/mapper/{}", mapper_name);
    log_msg(&format!("Successfully unlocked LUKS volume: {}", mapper_dev));
    Ok(mapper_dev)
}

pub(crate) fn lock_luks_partition(mapper_name: &str) -> Result<(), String> {
    log_msg(&format!("Closing LUKS mapped volume: {}", mapper_name));
    let _ = Command::new("sudo").args(&["-n", "cryptsetup", "close", mapper_name]).status();
    Ok(())
}

pub(crate) fn format_file_size(bytes: u64) -> String {
    let gb = bytes as f64 / (1024.0 * 1024.0 * 1024.0);
    if gb >= 1.0 {
        format!("{:.2} GB", gb)
    } else {
        let mb = bytes as f64 / (1024.0 * 1024.0);
        format!("{:.1} MB", mb)
    }
}

pub(crate) fn mount_chroot_environment(part_path: &str) -> Result<String, String> {
    let mnt_root = "/mnt/pulsar";
    let _ = fs::create_dir_all(mnt_root);

    // If the partition is encrypted with LUKS, verify if it is unlocked or redirect to the mapper
    let is_luks = exec_cmd(&format!("cryptsetup isLuks {} 2>/dev/null", part_path)).is_ok()
        || exec_cmd(&format!("blkid -t TYPE=crypto_LUKS -o device {} 2>/dev/null", part_path)).map(|o| !o.trim().is_empty()).unwrap_or(false);

    let target_dev = if is_luks {
        let clean = part_path.trim_start_matches("/dev/").replace('/', "_");
        let holders_dir = format!("/sys/class/block/{}/holders", clean);
        let mut mapped = None;
        if let Ok(entries) = fs::read_dir(&holders_dir) {
            for entry in entries.flatten() {
                let name = entry.file_name().to_string_lossy().to_string();
                if !name.is_empty() {
                    mapped = Some(format!("/dev/mapper/{}", name));
                    break;
                }
            }
        }
        match mapped {
            Some(dev) => dev,
            None => {
                return Err(format!(
                    "La partición {} está cifrada con LUKS y debe ser desbloqueada antes de montar el entorno chroot.",
                    part_path
                ));
            }
        }
    } else {
        part_path.to_string()
    };

    log_msg(&format!("Mounting Pulsar OS (@) from {} at {}...", target_dev, mnt_root));
    let mount_res = exec_cmd(&format!("mountpoint -q {} || mount -t btrfs -o subvol=@,noatime,compress=zstd:1 {} {}", mnt_root, target_dev, mnt_root));
    if mount_res.is_err() {
        let _ = exec_cmd(&format!("mountpoint -q {} || mount -t btrfs -o noatime,compress=zstd:1 {} {} 2>/dev/null || true", mnt_root, target_dev, mnt_root));
    }

    if exec_cmd(&format!("mountpoint -q {}", mnt_root)).is_err() {
        return Err(format!("No se pudo montar el sistema raíz de Pulsar OS desde {}. ¿Es una partición Btrfs válida?", target_dev));
    }

    let home_path = format!("{}/home", mnt_root);
    let _ = fs::create_dir_all(&home_path);
    let _ = exec_cmd(&format!("mountpoint -q {} || mount -t btrfs -o subvol=@home,noatime,compress=zstd:1 {} {} 2>/dev/null || true", home_path, target_dev, home_path));

    // Mount EFI partition if present
    if let Ok(out) = exec_cmd("blkid -t TYPE=vfat -o device | head -n 1") {
        let efi_dev = out.trim();
        if !efi_dev.is_empty() {
            let efi_path = format!("{}/boot/efi", mnt_root);
            let _ = fs::create_dir_all(&efi_path);
            let _ = exec_cmd(&format!("mountpoint -q {} || mount {} {}", efi_path, efi_dev, efi_path));
        }
    }

    // Mount virtual filesystems
    for d in &["dev", "proc", "sys", "run"] {
        let target_dir = format!("{}/{}", mnt_root, d);
        let _ = fs::create_dir_all(&target_dir);
        let _ = exec_cmd(&format!("mountpoint -q {} || mount --bind /{} {}", target_dir, d, target_dir));
    }

    if Path::new("/sys/firmware/efi/efivars").exists() {
        let efivars_target = format!("{}/sys/firmware/efi/efivars", mnt_root);
        let _ = fs::create_dir_all(&efivars_target);
        let _ = exec_cmd(&format!("mountpoint -q {} || mount --bind /sys/firmware/efi/efivars {}", efivars_target, efivars_target));
    }

    // Copy DNS config so network works inside chroot
    let _ = exec_cmd(&format!("cp -L /etc/resolv.conf {}/etc/resolv.conf 2>/dev/null || true", mnt_root));

    Ok(mnt_root.to_string())
}

pub(crate) fn scan_external_drives() -> Vec<ExternalDrive> {
    let mut drives = Vec::new();
    let cmd_res = if is_root() {
        Command::new("lsblk").args(&["-P", "-o", "NAME,LABEL,UUID,FSTYPE,SIZE,TRAN,RM,HOTPLUG,MOUNTPOINTS,TYPE"]).output()
    } else {
        Command::new("sudo").args(&["-n", "lsblk", "-P", "-o", "NAME,LABEL,UUID,FSTYPE,SIZE,TRAN,RM,HOTPLUG,MOUNTPOINTS,TYPE"]).output()
            .or_else(|_| Command::new("lsblk").args(&["-P", "-o", "NAME,LABEL,UUID,FSTYPE,SIZE,TRAN,RM,HOTPLUG,MOUNTPOINTS,TYPE"]).output())
    };

    if let Ok(out) = cmd_res {
        let text = String::from_utf8_lossy(&out.stdout);
        for line in text.lines() {
            let get_val = |key: &str| -> String {
                let re = Regex::new(&format!(r#"{}=\"([^\"]*)\""#, key)).unwrap();
                re.captures(line).and_then(|c| c.get(1)).map(|m| m.as_str().to_string()).unwrap_or_default()
            };

            let name = get_val("NAME");
            let label = get_val("LABEL");
            let fstype = get_val("FSTYPE");
            let tran = get_val("TRAN");
            let rm = get_val("RM");
            let hotplug = get_val("HOTPLUG");
            let dev_type = get_val("TYPE");
            let mountpoints = get_val("MOUNTPOINTS");
            let size = get_val("SIZE");

            if name.is_empty() || name.starts_with("loop") || name.starts_with("zram") || name.starts_with("sr") {
                continue;
            }
            if label == "PULSAR_ISO" || label == "PULSAR_RECOVERY" || label == "archiso" || label == "LIVE" {
                continue;
            }
            if dev_type == "disk" && fstype.is_empty() {
                continue;
            }

            let is_removable = tran == "usb" || rm == "1" || hotplug == "1";
            if !is_removable && !name.starts_with("sd") {
                continue;
            }

            if label == "PULSAR_OS" {
                continue;
            }

            let part_dev = format!("/dev/{}", name);
            let mount_point = if !mountpoints.is_empty() {
                mountpoints.split_whitespace().next().unwrap_or("").to_string()
            } else if !fstype.is_empty() {
                let mnt = format!("/media/{}", name);
                let _ = fs::create_dir_all(&mnt);
                let _ = Command::new("sudo").args(&["-n", "mount", &part_dev, &mnt]).output();
                mnt
            } else {
                continue;
            };

            drives.push(ExternalDrive {
                name,
                label: if !label.is_empty() { label } else { format!("Drive ({})", part_dev) },
                mount_point,
                fstype,
                size,
                is_removable,
            });
        }
    }
    drives
}

pub(crate) fn copy_folder_with_progress<F, L>(
    src: &str,
    dst: &str,
    progress: F,
    log: L,
) -> Result<(), String>
where
    F: Fn(f64, &str) + Send + Sync + 'static,
    L: Fn(&str) + Send + Sync + 'static,
{
    log(&format!("Starting copy: {} -> {}", src, dst));
    progress(0.05, "Preparing copy transfer...");

    let src_p = Path::new(src);
    let folder_name = src_p.file_name().and_then(|n| n.to_str()).unwrap_or("backup");
    let target_dest = format!("{}/{}", dst, folder_name);

    let _ = fs::create_dir_all(&target_dest);

    let has_rsync = Command::new("which").arg("rsync").status().map(|s| s.success()).unwrap_or(false);
    let cmd = if has_rsync {
        format!("rsync -aHAX --info=progress2 \"{}/\" \"{}/\"", src, target_dest)
    } else {
        format!("cp -a \"{}/.\" \"{}/\"", src, target_dest)
    };

    progress(0.20, &format!("Copying {} to destination drive...", folder_name));
    exec_cmd_stream(&cmd, &log)?;

    progress(0.95, "Syncing files to storage...");
    let _ = exec_cmd("sync");

    progress(1.0, "Copy completed successfully!");
    log(&format!("Successfully copied {} to {}", src, target_dest));
    Ok(())
}

