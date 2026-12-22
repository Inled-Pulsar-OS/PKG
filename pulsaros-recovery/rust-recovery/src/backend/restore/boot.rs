//! Kernel/initramfs deployment and bootloader alignment after a restore.
use crate::backend::demo::is_demo_mode;
use crate::backend::models::{AppType, BtrfsTarget, InstalledApp, PreservedSettings, RecoveryMode};
use crate::backend::host::{exec_cmd, exec_cmd_stream};
use crate::backend::images::{detect_local_image, is_valid_base_squashfs};
use regex::Regex;
use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};
use std::fs::{self, File};
use std::io::BufReader;
use std::os::unix::fs::{MetadataExt, PermissionsExt};
use std::path::Path;
use std::thread;
#[allow(unused_imports)]
use super::*;
pub(crate) fn deploy_boot_and_recovery_kernels<L>(new_root: &str, btrfs_uuid: &str, log: &L)
where
    L: Fn(&str) + Send + Sync + 'static,
{
    log("Verifying and deploying boot and recovery kernels into @/boot and ESP...");

    let boot_dir = format!("{}/boot", new_root);
    let _ = fs::create_dir_all(&boot_dir);

    // 1. Locate and deploy recovery kernel & initramfs
    let rec_kernel_sources = [
        "/run/live/medium/live/vmlinuz",
        "/run/live/medium/vmlinuz",
        "/run/live/medium/recovery/vmlinuz-recovery",
        "/run/live/medium/boot/vmlinuz-recovery",
        "/tmp/pulsar_recovery/boot/vmlinuz-recovery",
        "/tmp/pulsar_recovery/vmlinuz-recovery",
        "/tmp/pulsar_recovery/live/vmlinuz",
        "/recovery/vmlinuz-recovery",
        "/lib/live/mount/medium/live/vmlinuz",
        "/lib/live/mount/medium/vmlinuz",
    ];
    let rec_initrd_sources = [
        "/run/live/medium/live/initrd.img",
        "/run/live/medium/initrd.img",
        "/run/live/medium/recovery/initramfs-recovery.img",
        "/run/live/medium/boot/initramfs-recovery.img",
        "/tmp/pulsar_recovery/boot/initramfs-recovery.img",
        "/tmp/pulsar_recovery/initramfs-recovery.img",
        "/tmp/pulsar_recovery/live/initrd.img",
        "/recovery/initramfs-recovery.img",
        "/lib/live/mount/medium/live/initrd.img",
        "/lib/live/mount/medium/initrd.img",
    ];

    let mut rec_k_found: Option<String> = None;
    for src in &rec_kernel_sources {
        if Path::new(src).exists() {
            rec_k_found = Some(src.to_string());
            break;
        }
    }
    if rec_k_found.is_none() {
        if let Ok(entries) = fs::read_dir("/boot") {
            for entry in entries.flatten() {
                let name = entry.file_name().to_string_lossy().to_string();
                if name.starts_with("vmlinuz") && !name.ends_with(".kver") {
                    rec_k_found = Some(entry.path().to_string_lossy().to_string());
                    break;
                }
            }
        }
    }

    if let Some(src) = rec_k_found {
        let dest = format!("{}/vmlinuz-recovery", boot_dir);
        let _ = exec_cmd(&format!("cp -f {} {}", src, dest));
        log(&format!("Restored recovery kernel to {} from {}", dest, src));
    }

    let mut rec_initrd_found: Option<String> = None;
    for src in &rec_initrd_sources {
        if Path::new(src).exists() {
            rec_initrd_found = Some(src.to_string());
            break;
        }
    }
    if rec_initrd_found.is_none() {
        if let Ok(entries) = fs::read_dir("/boot") {
            for entry in entries.flatten() {
                let name = entry.file_name().to_string_lossy().to_string();
                if name.starts_with("initrd") || name.starts_with("initramfs") {
                    rec_initrd_found = Some(entry.path().to_string_lossy().to_string());
                    break;
                }
            }
        }
    }

    if let Some(src) = rec_initrd_found {
        let dest = format!("{}/initramfs-recovery.img", boot_dir);
        let _ = exec_cmd(&format!("cp -f {} {}", src, dest));
        log(&format!("Restored recovery initramfs to {} from {}", dest, src));
    }

    // 2. Ensure OS kernel naming aliases exist in @/boot
    let mut found_kernel: Option<String> = None;
    let mut found_initrd: Option<String> = None;
    if let Ok(entries) = fs::read_dir(&boot_dir) {
        for entry in entries.flatten() {
            let p = entry.path();
            let name = p.file_name().and_then(|n| n.to_str()).unwrap_or_default();
            if name.starts_with("vmlinuz") && !name.contains("recovery") && !name.ends_with(".kver") {
                found_kernel = Some(p.to_string_lossy().to_string());
            }
            if (name.starts_with("initramfs") || name.starts_with("initrd")) && !name.contains("recovery") && !name.contains("fallback") && !name.contains("ucode") {
                found_initrd = Some(p.to_string_lossy().to_string());
            }
        }
    }

    // Fallback search for initrd if not in rootfs
    if found_initrd.is_none() {
        let alt_initrd_sources = [
            "/boot/initramfs-6.1-x86_64.img",
            "/boot/initramfs-linux.img",
            "/tmp/pulsar_recovery/boot/initramfs-6.1-x86_64.img",
            "/run/live/medium/boot/initramfs-6.1-x86_64.img",
            "/run/live/medium/boot/initramfs-linux.img",
        ];
        for alt in &alt_initrd_sources {
            if Path::new(alt).exists() {
                found_initrd = Some(alt.to_string());
                break;
            }
        }
    }

    if let Some(k) = &found_kernel {
        log(&format!("Detected main OS kernel: {}", k));
        let targets = ["vmlinuz-6.1-x86_64", "vmlinuz-linux", "vmlinuz"];
        for t in &targets {
            let dest = format!("{}/{}", boot_dir, t);
            if !Path::new(&dest).exists() || &dest != k {
                let _ = exec_cmd(&format!("cp -f {} {}", k, dest));
                log(&format!("Created kernel alias: {} -> {}", dest, k));
            }
        }
    }

    if let Some(i) = &found_initrd {
        log(&format!("Detected main OS initrd: {}", i));
        let targets = ["initramfs-6.1-x86_64.img", "initramfs-linux.img"];
        for t in &targets {
            let dest = format!("{}/{}", boot_dir, t);
            if !Path::new(&dest).exists() || &dest != i {
                let _ = exec_cmd(&format!("cp -f {} {}", i, dest));
                log(&format!("Created initramfs alias: {} -> {}", dest, i));
            }
        }
    }

    // Enforce UEFI-compatible permissions on @/boot and all boot assets
    let _ = exec_cmd(&format!("chmod 755 {}", boot_dir));
    let _ = exec_cmd(&format!("chmod 644 {}/*", boot_dir));
    let _ = exec_cmd(&format!("chown -R 0:0 {}", boot_dir));

    // Copy microcode files if present on host / recovery medium
    let ucode_sources = [
        "/tmp/pulsar_recovery/amd-ucode.img",
        "/run/live/medium/amd-ucode.img",
        "/boot/amd-ucode.img",
        "/tmp/pulsar_recovery/intel-ucode.img",
        "/run/live/medium/intel-ucode.img",
        "/boot/intel-ucode.img",
    ];
    for u in &ucode_sources {
        if Path::new(u).exists() {
            let fname = Path::new(u).file_name().and_then(|n| n.to_str()).unwrap_or_default();
            let dest = format!("{}/{}", boot_dir, fname);
            if !Path::new(&dest).exists() {
                let _ = exec_cmd(&format!("cp -f {} {}", u, dest));
            }
        }
    }

    // 3. Mount and configure ESP / rEFInd
    let esp_mnt = "/tmp/pulsar_esp_mount";
    let _ = fs::create_dir_all(esp_mnt);
    let _ = exec_cmd(&format!("umount -l {} 2>/dev/null || true", esp_mnt));

    if let Ok(out) = exec_cmd("blkid -t TYPE=vfat -o device | head -n 1") {
        let efi_dev = out.trim();
        if !efi_dev.is_empty() {
            if exec_cmd(&format!("mount {} {}", efi_dev, esp_mnt)).is_ok() {
                log(&format!("Mounted ESP on {} for bootloader alignment...", esp_mnt));

                // Copy recovery kernels to ESP as well
                let efi_rec_dir = format!("{}/EFI/recovery", esp_mnt);
                let _ = fs::create_dir_all(&efi_rec_dir);
                let _ = exec_cmd(&format!("cp -f {}/vmlinuz-recovery {}/vmlinuz-recovery 2>/dev/null || true", boot_dir, efi_rec_dir));
                let _ = exec_cmd(&format!("cp -f {}/initramfs-recovery.img {}/initramfs-recovery.img 2>/dev/null || true", boot_dir, efi_rec_dir));

                // Align refind.conf UUIDs
                let refind_confs = [
                    format!("{}/EFI/refind/refind.conf", esp_mnt),
                    format!("{}/EFI/BOOT/refind.conf", esp_mnt),
                ];
                for rc in &refind_confs {
                    if Path::new(rc).exists() {
                        if let Ok(content) = fs::read_to_string(rc) {
                            let re = Regex::new(r"root=UUID=[a-fA-F0-9-]+").unwrap();
                            let updated = re.replace_all(&content, &format!("root=UUID={}", btrfs_uuid)).to_string();
                            let _ = fs::write(rc, updated);
                            log(&format!("Updated root UUID in {} to {}", rc, btrfs_uuid));
                        }
                    }
                }

                let _ = exec_cmd(&format!("umount -l {}", esp_mnt));
            }
        }
    }
}

