//! Recovery image discovery and validation (local partition, USB, files).
use crate::backend::models::{LocalImage, AppType, BtrfsTarget, DiscoveredImage, EncryptedTarget, ExternalDrive, InstalledApp};
use crate::backend::host::*;
use regex::Regex;
use std::fs::{self, OpenOptions};
use std::io::{BufRead, BufReader, Write};
use std::path::Path;
use std::process::{Command, Stdio};
use std::thread;
#[allow(unused_imports)]
use super::*;

pub(crate) fn is_valid_base_squashfs(path: &str) -> bool {
    let p = Path::new(path);
    if !p.exists() {
        return false;
    }

    // Explicitly REJECT the dedicated recovery OS environment (never restore recovery OS over @ root)
    let p_lower = path.to_lowercase();
    if p_lower.contains("recovery/filesystem.squashfs")
        || p_lower.contains("recovery/live/filesystem.squashfs")
        || p_lower.contains("recovery-filesystem.squashfs")
        || p_lower.contains("recovery.squashfs")
        || p_lower.contains("pulsar_recovery/filesystem.squashfs")
        || p_lower.contains("pulsar_recovery/live/filesystem.squashfs")
        || p_lower.contains("/boot/live/filesystem.squashfs")
        || p_lower.contains("/boot/recovery")
        || p_lower.contains("/boot/filesystem.squashfs")
    {
        return false;
    }

    // Inspect the squashfs: confirm it contains gnome-shell (desktop OS).
    // The recovery squashfs is a minimal Openbox rescue system and has NO gnome-shell.
    if let Ok(out) = Command::new("unsquashfs").args(&["-l", path, "usr/bin/gnome-shell"]).output() {
        if String::from_utf8_lossy(&out.stdout).contains("gnome-shell") {
            // Definite desktop OS
        } else {
            // Reject if it contains openbox rescue environment
            if let Ok(out_ob) = Command::new("unsquashfs").args(&["-l", path, "etc/xdg/openbox"]).output() {
                if String::from_utf8_lossy(&out_ob.stdout).contains("openbox") {
                    return false;
                }
            }
        }
    }

    // Must not be a kernel or initramfs file
    let fname = p.file_name().and_then(|n| n.to_str()).unwrap_or_default();
    if fname.starts_with("initramfs") || fname.starts_with("vmlinuz") {
        return false;
    }
    if let Ok(meta) = fs::metadata(path) {
        // Base desktop rootfs squashfs must be at least 400 MB
        if meta.len() < 400 * 1024 * 1024 {
            return false;
        }
    } else {
        return false;
    }
    // Superblock verification using unsquashfs -s
    Command::new("unsquashfs")
        .args(&["-s", path])
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .status()
        .map(|s| s.success())
        .unwrap_or(false)
}

pub(crate) fn scan_dir_for_squashfs(dir: &Path, depth: usize, dev_label: &str, out: &mut Vec<DiscoveredImage>) {
    if depth > 4 {
        return;
    }
    if let Ok(entries) = fs::read_dir(dir) {
        for entry in entries.flatten() {
            let path = entry.path();
            if path.is_dir() {
                let dname = path.file_name().and_then(|n| n.to_str()).unwrap_or_default();
                if dname == "proc" || dname == "sys" || dname == "dev" || dname == "run" {
                    continue;
                }
                scan_dir_for_squashfs(&path, depth + 1, dev_label, out);
            } else if path.is_file() {
                let name = path.file_name().and_then(|n| n.to_str()).unwrap_or_default().to_string();
                if name.ends_with(".squashfs") || name.ends_with(".sfs") {
                    let full_p = path.to_string_lossy().to_string();
                    if is_valid_base_squashfs(&full_p) {
                        let size_str = if let Ok(meta) = fs::metadata(&path) {
                            format_file_size(meta.len())
                        } else {
                            "Unknown size".to_string()
                        };
                        out.push(DiscoveredImage {
                            file_path: full_p,
                            filename: name,
                            size_str,
                            device_label: dev_label.to_string(),
                        });
                    }
                }
            }
        }
    }
}

pub(crate) fn scan_usb_devices() -> Vec<DiscoveredImage> {
    let mut images: Vec<DiscoveredImage> = Vec::new();
    let usb_base_mnt = "/tmp/pulsar_usb_mnt";
    let _ = fs::create_dir_all(usb_base_mnt);

    // 1. Scan removable USB storage devices via lsblk
    if let Ok(out) = Command::new("sudo").args(&["-n", "lsblk", "-P", "-o", "NAME,LABEL,UUID,FSTYPE,SIZE,TRAN,RM,HOTPLUG,MOUNTPOINTS,TYPE"]).output() {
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

            if name.is_empty() || name.starts_with("loop") || name.starts_with("zram") || name.starts_with("sr") {
                continue;
            }

            // Exclude current boot ISO/live recovery medium from the external USB list
            if label == "PULSAR_ISO" || label == "PULSAR_RECOVERY" || label == "archiso" || label == "LIVE" {
                continue;
            }

            // Exclude main internal disk partitions unless removable USB
            let is_removable = tran == "usb" || rm == "1" || hotplug == "1";
            if !is_removable && !name.starts_with("sd") {
                continue;
            }

            if dev_type == "disk" && fstype.is_empty() {
                continue;
            }

            let part_dev = format!("/dev/{}", name);

            if !fstype.is_empty() {
                let dev_title = if !label.is_empty() {
                    label.clone()
                } else if is_removable {
                    format!("USB Drive ({})", name)
                } else {
                    format!("Removable Drive ({})", name)
                };

                // Check if already mounted
                if !mountpoints.is_empty() {
                    for mnt in mountpoints.split_whitespace() {
                        scan_dir_for_squashfs(Path::new(mnt), 0, &dev_title, &mut images);
                    }
                } else {
                    // Mount temporarily in ro mode
                    let temp_mnt = format!("{}/{}", usb_base_mnt, name);
                    let _ = fs::create_dir_all(&temp_mnt);
                    if Command::new("sudo").args(&["-n", "mount", "-o", "ro", &part_dev, &temp_mnt]).status().map(|s| s.success()).unwrap_or(false) {
                        let prev_len = images.len();
                        scan_dir_for_squashfs(Path::new(&temp_mnt), 0, &dev_title, &mut images);
                        // If no images found, cleanly unmount and remove dir
                        if images.len() == prev_len {
                            let _ = Command::new("sudo").args(&["-n", "umount", &temp_mnt]).output();
                            let _ = fs::remove_dir(&temp_mnt);
                        }
                    }
                }
            }
        }
    }

    // 2. Scan standard media mounts
    let media_dirs = ["/media", "/run/media", "/mnt", "/recovery"];
    for m in &media_dirs {
        if Path::new(m).exists() {
            scan_dir_for_squashfs(Path::new(m), 0, "Mounted Storage", &mut images);
        }
    }

    // Deduplicate by file_path
    let mut deduped: Vec<DiscoveredImage> = Vec::new();
    for img in images {
        if !deduped.iter().any(|d| d.file_path == img.file_path) {
            deduped.push(img);
        }
    }
    deduped
}

/// Minimum size of a plausible full system image (a stream of the real rootfs is
/// several GB; anything below this is a stub or a truncated copy).
const MIN_IMAGE_BYTES: u64 = 200 * 1024 * 1024;

/// `rootfs.btrfs.zst`: `btrfs send | zstd`, the fast-install image that the
/// installer keeps on the recovery partition. Checked by its magic, which is
/// cheap, instead of decompressing the whole thing.
pub(crate) fn is_valid_btrfs_stream(path: &str) -> bool {
    use std::io::Read;
    let size = fs::metadata(path).map(|m| m.len()).unwrap_or(0);
    if size < MIN_IMAGE_BYTES {
        return false;
    }
    let Ok(mut child) = Command::new("zstd").args(["-dc", "-q", path]).stdout(Stdio::piped()).stderr(Stdio::null()).spawn() else {
        return false;
    };
    let mut magic = [0u8; 12];
    let ok = child
        .stdout
        .as_mut()
        .map(|o| o.read_exact(&mut magic).is_ok() && &magic == b"btrfs-stream")
        .unwrap_or(false);
    let _ = child.kill();
    let _ = child.wait();
    ok
}

fn check_local_candidate(path: &str) -> Option<LocalImage> {
    if !Path::new(path).exists() {
        return None;
    }
    if path.ends_with(".btrfs.zst") {
        is_valid_btrfs_stream(path).then(|| LocalImage::BtrfsStream(path.to_string()))
    } else {
        is_valid_base_squashfs(path).then(|| LocalImage::Squashfs(path.to_string()))
    }
}

/// Looks for the system image that ships with this computer: the one the
/// installer stored on the PULSAR_RECOVERY partition, or the one on the live
/// medium. Prefers the fast btrfs stream, then the squashfs.
pub(crate) fn detect_local_image<L>(log: &L) -> Option<LocalImage>
where
    L: Fn(&str) + Send + Sync + 'static,
{
    log("Scanning storage devices for the Pulsar OS system image...");

    let rec_mnt = "/tmp/pulsar_recovery";
    let _ = fs::create_dir_all(rec_mnt);

    // 1. Mount the recovery partition by label
    let _ = Command::new("sudo").args(["-n", "mount", "/dev/disk/by-label/PULSAR_RECOVERY", rec_mnt]).output();
    let _ = Command::new("sudo").args(["-n", "mount", "-L", "PULSAR_RECOVERY", rec_mnt]).output();

    let image_names = [
        "images/rootfs.btrfs.zst",
        "rootfs.btrfs.zst",
        "recovery/images/rootfs.btrfs.zst",
        "images/pulsaros-base.squashfs",
        "pulsaros-base.squashfs",
        "recovery/images/pulsaros-base.squashfs",
        "live/x86_64/airootfs.sfs",
        "arch/x86_64/airootfs.sfs",
        "images/x86_64/airootfs.sfs",
        "images/airootfs.sfs",
        "airootfs.sfs",
    ];

    let search_roots = [
        "/tmp/pulsar_recovery",
        "/recovery",
        "/mnt/recovery",
        "/run/live/medium",
        "/lib/live/mount/medium",
        "/run/archiso/bootmnt",
        "/var/lib/pulsar",
    ];

    for root in &search_roots {
        for img in &image_names {
            let full = format!("{}/{}", root, img);
            if let Some(found) = check_local_candidate(&full) {
                log(&format!("Verified system image at: {}", full));
                return Some(found);
            }
        }
    }

    // 2. Look inside every block device and unlocked mapper target
    let mut dev_list = Vec::new();
    if let Ok(out) = Command::new("sudo").args(["-n", "blkid", "-o", "device"]).output() {
        for dev in String::from_utf8_lossy(&out.stdout).lines() {
            let dev = dev.trim();
            if !dev.is_empty() && !dev.contains("loop") && !dev.contains("zram") {
                dev_list.push(dev.to_string());
            }
        }
    }
    if let Ok(entries) = fs::read_dir("/dev/mapper") {
        for entry in entries.flatten() {
            let path = entry.path();
            let fname = path.file_name().and_then(|n| n.to_str()).unwrap_or_default();
            if fname != "control" && !dev_list.iter().any(|d| d == &path.to_string_lossy()) {
                dev_list.push(path.to_string_lossy().to_string());
            }
        }
    }

    for dev in &dev_list {
        let temp_mnt = format!("/tmp/mnt_{}", dev.replace('/', "_"));
        let _ = fs::create_dir_all(&temp_mnt);
        let mounted = Command::new("sudo").args(["-n", "mount", "-o", "ro", dev, &temp_mnt]).status().map(|s| s.success()).unwrap_or(false)
            || Command::new("sudo").args(["-n", "mount", "-o", "ro,subvolid=5", dev, &temp_mnt]).status().map(|s| s.success()).unwrap_or(false);
        if mounted {
            for img in &image_names {
                let p = format!("{}/{}", temp_mnt, img);
                if let Some(found) = check_local_candidate(&p) {
                    log(&format!("Verified system image on {} at: {}", dev, p));
                    return Some(found);
                }
            }
            let _ = Command::new("sudo").args(["-n", "umount", &temp_mnt]).output();
            let _ = fs::remove_dir(&temp_mnt);
        }
    }

    log("[Notice] No system image found on this computer.");
    None
}

