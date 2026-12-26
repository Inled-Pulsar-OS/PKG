//! The restore sequence itself.
use crate::backend::demo::is_demo_mode;
use crate::backend::models::{AppType, BtrfsTarget, InstalledApp, PreservedSettings, RecoveryMode};
use crate::backend::host::{exec_cmd, exec_cmd_stream};
use crate::backend::images::{detect_local_image, is_valid_base_squashfs};
use crate::backend::models::LocalImage;
use regex::Regex;
use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};
use std::fs::{self, File};
use std::io::BufReader;
use std::os::unix::fs::{MetadataExt, PermissionsExt};
use std::path::Path;
use std::thread;
#[allow(unused_imports)]
use super::*;
use super::accounts::{collect_accounts, restore_accounts, PreservedAccounts};
use super::boot::deploy_boot_and_recovery_kernels;
use super::accounts::*;
pub(crate) fn run_restoration<F, L>(
    target: &BtrfsTarget,
    mode: RecoveryMode,
    apps_to_reinstall: Vec<InstalledApp>,
    progress: F,
    log: L,
) -> Result<(), String>
where
    F: Fn(f64, &str) + Send + Sync + 'static,
    L: Fn(&str) + Send + Sync + 'static,
{
    if is_demo_mode() {
        log("═════════════════════════════════════════════════════════════");
        log("   [MODO DEMO / SIMULACIÓN ACTIVO — DRY RUN]");
        log("   Ningún comando destructivo será ejecutado.");
        log("   Tus discos y particiones se mantienen 100% intactos.");
        log("═════════════════════════════════════════════════════════════");
        
        progress(0.10, "[DEMO] Simulando montaje seguro del Btrfs pool...");
        log(&format!("[DEMO] Simulación: mount -t btrfs {} /tmp/pulsar_btrfs_pool", target.part_path));
        thread::sleep(std::time::Duration::from_millis(600));

        progress(0.25, "[DEMO] Simulando preservación de usuarios (UID >= 1000)...");
        log("[DEMO] Simulación: Copiando identidades desde /etc/passwd y @home");
        thread::sleep(std::time::Duration::from_millis(600));

        progress(0.45, "[DEMO] Simulando rotación de subvolumen @ a @_backup_demo...");
        log("[DEMO] Simulación: btrfs subvolume snapshot @ @_backup_demo");
        thread::sleep(std::time::Duration::from_millis(700));

        progress(0.70, "[DEMO] Simulando descompresión del sistema (squashfs)...");
        match &mode {
            RecoveryMode::CustomImage(p) => log(&format!("[DEMO] Simulación: unsquashfs -f -d /tmp/pulsar_btrfs_pool/@ {}", p)),
            RecoveryMode::Local => log("[DEMO] Simulación: unsquashfs -f -d /tmp/pulsar_btrfs_pool/@ /run/archiso/bootmnt/..."),
        }
        thread::sleep(std::time::Duration::from_millis(900));

        if !apps_to_reinstall.is_empty() {
            progress(0.85, &format!("[DEMO] Simulating reinstallation of {} user applications and drivers...", apps_to_reinstall.len()));
            log(&format!("[DEMO] Preserved applications to reinstall: {:?}", apps_to_reinstall.iter().map(|a| &a.id).collect::<Vec<_>>()));
            thread::sleep(std::time::Duration::from_millis(600));
        }

        progress(0.90, "[DEMO] Simulando sincronización de /etc/fstab y entradas UEFI...");
        log("[DEMO] Simulación: Actualizando UUID de partición y regenerando bootloader");
        thread::sleep(std::time::Duration::from_millis(600));

        progress(1.0, "[DEMO] ¡Restauración simulada con éxito! (Discos intactos)");
        log("[DEMO] Proceso de simulación finalizado correctamente. Cero modificaciones.");
        return Ok(());
    }

    let btrfs_mnt = "/tmp/pulsar_btrfs_pool";
    let _ = fs::create_dir_all(btrfs_mnt);

    // 1. Unmount any busy mounts
    let _ = exec_cmd(&format!("umount -l {} 2>/dev/null || true", btrfs_mnt));
    let _ = exec_cmd(&format!("umount -l {}* 2>/dev/null || true", target.part_path));

    progress(0.10, "Mounting Btrfs pool...");
    log("Mounting Btrfs root pool without subvolume...");
    exec_cmd(&format!("mount -t btrfs {} {}", target.part_path, btrfs_mnt))?;

    // 2. Collect existing user accounts from the old @ subvolume and @home.
    // The account databases are rebuilt after unpacking (see
    // `restore_accounts`) instead of appended to, so duplicate names/GIDs and
    // stale live-session memberships cannot survive a restore.
    progress(0.20, "Preserving user accounts and identities...");
    log("Collecting user accounts from old /etc and @home (UID >= 1000)...");
    let old_root = format!("{}/@", btrfs_mnt);
    let home_dir = format!("{}/@home", btrfs_mnt);
    let preserved = collect_accounts(&old_root, &home_dir, &log);
    log(&format!(
        "Preserved {} real user account(s): {:?}",
        preserved.usernames.len(),
        preserved.usernames
    ));

    // Also check for existing /etc/crypttab to preserve LUKS configuration
    let mut preserved_crypttab: Option<String> = None;
    let old_crypttab = format!("{}/etc/crypttab", old_root);
    if let Ok(c) = exec_cmd(&format!("cat {} 2>/dev/null || true", old_crypttab)) {
        if !c.trim().is_empty() {
            log("Preserved existing /etc/crypttab disk encryption configuration.");
            preserved_crypttab = Some(c);
        }
    }

    // Preserve timezone, locale, language and keyboard layout
    let mut preserved_settings = PreservedSettings::default();
    if Path::new(&old_root).exists() {
        let old_localtime = format!("{}/etc/localtime", old_root);
        if let Ok(link) = fs::read_link(&old_localtime) {
            log(&format!("Preserved timezone symlink: {}", link.display()));
            preserved_settings.localtime_link = Some(link.to_string_lossy().to_string());
        }
        let old_timezone = format!("{}/etc/timezone", old_root);
        if let Ok(tz) = fs::read_to_string(&old_timezone) {
            let tz_trimmed = tz.trim();
            if !tz_trimmed.is_empty() {
                log(&format!("Preserved timezone: {}", tz_trimmed));
                preserved_settings.timezone = Some(tz_trimmed.to_string());
            }
        }
        let old_locale_conf = format!("{}/etc/locale.conf", old_root);
        if let Ok(lc) = fs::read_to_string(&old_locale_conf) {
            if !lc.trim().is_empty() {
                log("Preserved /etc/locale.conf language configuration.");
                preserved_settings.locale_conf = Some(lc);
            }
        }
        let old_locale_gen = format!("{}/etc/locale.gen", old_root);
        if let Ok(lg) = fs::read_to_string(&old_locale_gen) {
            if !lg.trim().is_empty() {
                log("Preserved /etc/locale.gen configuration.");
                preserved_settings.locale_gen = Some(lg);
            }
        }
        let old_def_locale = format!("{}/etc/default/locale", old_root);
        if let Ok(dl) = fs::read_to_string(&old_def_locale) {
            if !dl.trim().is_empty() {
                log("Preserved /etc/default/locale language configuration.");
                preserved_settings.default_locale = Some(dl);
            }
        }
        let old_vconsole = format!("{}/etc/vconsole.conf", old_root);
        if let Ok(vc) = fs::read_to_string(&old_vconsole) {
            if !vc.trim().is_empty() {
                log("Preserved /etc/vconsole.conf keyboard layout.");
                preserved_settings.vconsole_conf = Some(vc);
            }
        }
        let old_def_kb = format!("{}/etc/default/keyboard", old_root);
        if let Ok(dk) = fs::read_to_string(&old_def_kb) {
            if !dk.trim().is_empty() {
                log("Preserved /etc/default/keyboard layout.");
                preserved_settings.default_keyboard = Some(dk);
            }
        }
        let old_x11_kb = format!("{}/etc/X11/xorg.conf.d/00-keyboard.conf", old_root);
        if let Ok(xk) = fs::read_to_string(&old_x11_kb) {
            if !xk.trim().is_empty() {
                log("Preserved X11 keyboard configuration.");
                preserved_settings.x11_keyboard = Some(xk);
            }
        }
    }

    // 3. Resolve and verify the image BEFORE wiping anything
    let image = match mode {
        RecoveryMode::Local => {
            progress(0.25, "Locating the Pulsar OS system image...");
            match detect_local_image(&log) {
                Some(img) => img,
                None => {
                    log("ERROR: No system image found on this computer.");
                    return Err(NO_LOCAL_IMAGE.to_string());
                }
            }
        }
        RecoveryMode::CustomImage(path) => {
            progress(0.25, "Verifying selected recovery image...");
            log(&format!("Verifying image at: {}", path));
            if !is_valid_base_squashfs(&path) {
                return Err(format!(
                    "Selected recovery image at '{}' is invalid or corrupt.\nNo changes were made to your disk.",
                    path
                ));
            }
            LocalImage::Squashfs(path)
        }
    };

    // 4. Wipe and recreate @ root subvolume (SAFE: Image is 100% verified)
    progress(0.45, "Recreating @ root subvolume...");
    log("Cleaning nested mounts and removing old root (@) subvolume...");
    let _ = exec_cmd(&format!("umount -R {}/@ 2>/dev/null || true", btrfs_mnt));
    let _ = exec_cmd(&format!("umount -l {}/@ 2>/dev/null || true", btrfs_mnt));
    let _ = exec_cmd(&format!("btrfs subvolume delete -c {}/@ 2>/dev/null || btrfs subvolume delete {}/@ 2>/dev/null || rm -rf {}/@ 2>/dev/null || true", btrfs_mnt, btrfs_mnt, btrfs_mnt));
    if Path::new(&format!("{}/@", btrfs_mnt)).exists() {
        let _ = exec_cmd(&format!("btrfs subvolume delete -c {}/@ 2>/dev/null || btrfs subvolume delete {}/@ 2>/dev/null || true", btrfs_mnt, btrfs_mnt));
    }
    // A btrfs stream creates the subvolume itself; a squashfs needs an empty one.
    if matches!(image, LocalImage::Squashfs(_)) {
        log("Creating fresh root (@) subvolume...");
        exec_cmd(&format!("btrfs subvolume create {}/@", btrfs_mnt))?;
    }

    // Ensure @home exists
    let home_path = format!("{}/@home", btrfs_mnt);
    if !Path::new(&home_path).exists() {
        log("Creating @home subvolume...");
        exec_cmd(&format!("btrfs subvolume create {}", home_path))?;
    }

    // 5. Put the clean system into @
    progress(0.55, "Unpacking clean Pulsar OS rootfs into @...");
    match &image {
        LocalImage::Squashfs(path) => {
            log(&format!("Unsquashing {} into {}/@...", path, btrfs_mnt));
            exec_cmd_stream(&format!("unsquashfs -f -d {}/@ {}", btrfs_mnt, path), &log)?;
        }
        LocalImage::BtrfsStream(path) => {
            log(&format!("Receiving btrfs stream {} into {}...", path, btrfs_mnt));
            // The stream carries a read-only subvolume called @_ro: receive it, make a
            // writable @ out of it and drop the read-only copy.
            let _ = exec_cmd(&format!("btrfs subvolume delete {}/@_ro 2>/dev/null || true", btrfs_mnt));
            exec_cmd_stream(&format!("bash -o pipefail -c \"zstd -dc -T0 '{}' | btrfs receive {}\"", path, btrfs_mnt), &log)?;
            exec_cmd(&format!("btrfs subvolume snapshot {}/@_ro {}/@", btrfs_mnt, btrfs_mnt))?;
            let _ = exec_cmd(&format!("btrfs subvolume delete {}/@_ro", btrfs_mnt));
        }
    }

    // 6. Rebuild the account databases from the clean image plus the accounts
    // collected from the old system. Merging (instead of appending) removes
    // duplicate names/GIDs and stale live-session memberships, which otherwise
    // leave users without a valid primary group and break input device access,
    // GDM sessions and the lock screen after a restore.
    progress(0.85, "Re-injecting user credentials and settings...");
    log("Restoring user accounts into clean /etc...");
    let new_root = format!("{}/@", btrfs_mnt);

    restore_accounts(&preserved, &old_root, &new_root, &home_dir, &log)?;

    // Keep sudo usable even if the image's /etc/sudoers does not reference the
    // wheel/sudo groups.
    let sudoers_d = format!("{}/etc/sudoers.d", new_root);
    let _ = fs::create_dir_all(&sudoers_d);
    let _ = set_mode(&sudoers_d, 0o750);
    let wheel_rule = format!("{}/10-admin-wheel", sudoers_d);
    let _ = fs::write(&wheel_rule, "%wheel ALL=(ALL:ALL) ALL\n%sudo ALL=(ALL:ALL) ALL\n");
    let _ = set_mode(&wheel_rule, 0o440);
    for uname in &preserved.usernames {
        let user_rule = format!("{}/pulsaros-user-{}", sudoers_d, uname);
        let _ = fs::write(&user_rule, format!("{} ALL=(ALL:ALL) ALL\n", uname));
        let _ = set_mode(&user_rule, 0o440);
    }
    log("Rebuilt /etc/passwd, /etc/shadow, /etc/group and /etc/gshadow.");


    // Restore timezone, locale, language and keyboard configuration
    log("Restoring system timezone, language, and keyboard configuration...");
    if let Some(ref link) = preserved_settings.localtime_link {
        let dest = format!("{}/etc/localtime", new_root);
        let _ = fs::remove_file(&dest);
        let _ = exec_cmd(&format!("ln -s {} {}", link, dest));
        log(&format!("Restored timezone symlink: -> {}", link));
    } else if let Some(ref tz) = preserved_settings.timezone {
        let _ = fs::write(format!("{}/etc/timezone", new_root), tz);
        let tz_trimmed = tz.trim();
        let zoneinfo = format!("/usr/share/zoneinfo/{}", tz_trimmed);
        let dest = format!("{}/etc/localtime", new_root);
        let _ = fs::remove_file(&dest);
        let _ = exec_cmd(&format!("ln -s {} {}", zoneinfo, dest));
        log(&format!("Restored timezone: {}", tz_trimmed));
    }

    if let Some(ref lc) = preserved_settings.locale_conf {
        let _ = fs::write(format!("{}/etc/locale.conf", new_root), lc);
    }
    if let Some(ref lg) = preserved_settings.locale_gen {
        let _ = fs::write(format!("{}/etc/locale.gen", new_root), lg);
        let _ = exec_cmd(&format!("chroot {} locale-gen 2>/dev/null || true", new_root));
    }
    if let Some(ref dl) = preserved_settings.default_locale {
        let _ = fs::write(format!("{}/etc/default/locale", new_root), dl);
    }
    if let Some(ref vc) = preserved_settings.vconsole_conf {
        let _ = fs::write(format!("{}/etc/vconsole.conf", new_root), vc);
    }
    if let Some(ref dk) = preserved_settings.default_keyboard {
        let _ = fs::write(format!("{}/etc/default/keyboard", new_root), dk);
    }
    if let Some(ref xk) = preserved_settings.x11_keyboard {
        let x11_dir = format!("{}/etc/X11/xorg.conf.d", new_root);
        let _ = fs::create_dir_all(&x11_dir);
        let _ = fs::write(format!("{}/00-keyboard.conf", x11_dir), xk);
    }

    // Reinstall retained user applications and drivers
    if !apps_to_reinstall.is_empty() {
        progress(0.88, &format!("Reinstalling {} user applications & drivers...", apps_to_reinstall.len()));
        log(&format!("Reinstalling {} preserved user applications and drivers...", apps_to_reinstall.len()));

        let mut native_pkgs: Vec<String> = Vec::new();
        let mut flatpak_apps: Vec<String> = Vec::new();

        for app in &apps_to_reinstall {
            match app.app_type {
                AppType::Application | AppType::Driver => {
                    native_pkgs.push(app.id.clone());
                }
                AppType::Flatpak => {
                    flatpak_apps.push(app.id.clone());
                }
            }
        }

        if !native_pkgs.is_empty() {
            let is_arch = Path::new(&format!("{}/etc/arch-release", new_root)).exists();
            let is_debian = Path::new(&format!("{}/etc/debian_version", new_root)).exists();

            let _ = exec_cmd(&format!("cp -L /etc/resolv.conf {}/etc/resolv.conf 2>/dev/null || true", new_root));

            let pkg_chunk = native_pkgs.join(" ");
            if is_arch {
                log(&format!("Reinstalling Arch packages via pacman: {}", pkg_chunk));
                let res = exec_cmd_stream(
                    &format!("chroot {} pacman -Sy --noconfirm --needed {}", new_root, pkg_chunk),
                    &log,
                );
                if res.is_err() {
                    log("Batch pacman installation had missing targets. Retrying package by package...");
                    for pkg in &native_pkgs {
                        let _ = exec_cmd_stream(
                            &format!("chroot {} pacman -S --noconfirm --needed {}", new_root, pkg),
                            &log,
                        );
                    }
                }
            } else if is_debian {
                log(&format!("Reinstalling Debian packages via apt: {}", pkg_chunk));
                let res = exec_cmd_stream(
                    &format!("chroot {} apt-get update -y && chroot {} apt-get install -y --no-install-recommends {}", new_root, new_root, pkg_chunk),
                    &log,
                );
                if res.is_err() {
                    log("Batch apt installation had missing targets. Retrying package by package...");
                    for pkg in &native_pkgs {
                        let _ = exec_cmd_stream(
                            &format!("chroot {} apt-get install -y --no-install-recommends {}", new_root, pkg),
                            &log,
                        );
                    }
                }
            }
        }

        if !flatpak_apps.is_empty() {
            for fp in flatpak_apps {
                log(&format!("Restoring Flatpak application: {}", fp));
                let _ = exec_cmd(&format!("chroot {} flatpak install -y --noninteractive flathub {} 2>/dev/null || true", new_root, fp));
            }
        }
    }

    // 7. Regenerate clean /etc/fstab with correct UUID
    progress(0.90, "Configuring file systems and boot mounts...");
    log("Writing clean /etc/fstab for Btrfs subvolumes (@, @home)...");
    let btrfs_uuid = if !target.uuid.is_empty() {
        target.uuid.clone()
    } else {
        exec_cmd(&format!("blkid -s UUID -o value {}", target.part_path))?.trim().to_string()
    };

    // Find EFI partition on the same disk
    let efi_uuid = exec_cmd("blkid -t TYPE=vfat -s UUID -o value | head -n 1").unwrap_or_default().trim().to_string();

    let fstab_content = format!(
        "# /etc/fstab: Pulsar OS Btrfs Configuration\n\
        UUID={} /               btrfs   subvol=@,compress=zstd:1,space_cache=v2 0 0\n\
        UUID={} /home           btrfs   subvol=@home,compress=zstd:1,space_cache=v2 0 0\n\
        {}\n",
        btrfs_uuid,
        btrfs_uuid,
        if !efi_uuid.is_empty() {
            format!("UUID={} /boot/efi       vfat    umask=0077 0 2", efi_uuid)
        } else {
            "".to_string()
        }
    );

    let _ = fs::write("/tmp/pulsar_new_fstab", &fstab_content);
    let _ = exec_cmd(&format!("cp -f /tmp/pulsar_new_fstab {}/etc/fstab", new_root));

    // Restore or generate /etc/crypttab if LUKS encrypted
    if let Some(ref crypttab) = preserved_crypttab {
        let crypttab_path = format!("{}/etc/crypttab", new_root);
        let _ = fs::write(&crypttab_path, crypttab);
        log("Restored /etc/crypttab disk encryption configuration.");
    } else if target.part_path.starts_with("/dev/mapper/") {
        let mapper_name = target.part_path.strip_prefix("/dev/mapper/").unwrap_or("pulsar_cryptroot");
        if let Ok(out) = exec_cmd(&format!("cryptsetup status {} 2>/dev/null | grep device: || true", mapper_name)) {
            let backing_dev = out.split_whitespace().nth(1).unwrap_or("");
            if !backing_dev.is_empty() {
                if let Ok(luks_uuid) = exec_cmd(&format!("blkid -s UUID -o value {} 2>/dev/null || true", backing_dev)) {
                    let uuid_trimmed = luks_uuid.trim();
                    if !uuid_trimmed.is_empty() {
                        let crypttab_content = format!("{} UUID={} none luks,discard,initramfs\n", mapper_name, uuid_trimmed);
                        let _ = fs::write(format!("{}/etc/crypttab", new_root), crypttab_content);
                        log(&format!("Generated /etc/crypttab for mapper {} (LUKS UUID: {})", mapper_name, uuid_trimmed));
                    }
                }
            }
        }
    }

    // Deploy udev rule to hide recovery partition from file managers
    let udev_dir = format!("{}/etc/udev/rules.d", new_root);
    let _ = fs::create_dir_all(&udev_dir);
    let _ = fs::write(
        format!("{}/99-pulsaros-hide-recovery.rules", udev_dir),
        "# Hide PULSAR_RECOVERY partition from file managers and desktop\nENV{ID_FS_LABEL}==\"PULSAR_RECOVERY\", ENV{UDISKS_IGNORE}=\"1\", ENV{UDISKS_AUTO}=\"0\"\n"
    );

    // Deploy default non-empty SDDM wallpaper
    let sddm_dir = format!("{}/var/lib/pulsar-sddm", new_root);
    let _ = fs::create_dir_all(&sddm_dir);
    let _ = exec_cmd(&format!("chmod 777 {}", sddm_dir));
    let wallpaper_sources = [
        format!("{}/usr/share/backgrounds/pulsar-os-default.jpeg", new_root),
        format!("{}/usr/share/sddm/themes/Pulsar/pulsar-os-default.jpeg", new_root),
        format!("{}/usr/share/backgrounds/gnome/pulsar-wallpaper.png", new_root),
    ];
    for ws in &wallpaper_sources {
        if Path::new(ws).exists() {
            let _ = exec_cmd(&format!("cp -f {} {}/pulsar-wallpaper.png", ws, sddm_dir));
            let _ = exec_cmd(&format!("chmod 666 {}/pulsar-wallpaper.png", sddm_dir));
            log(&format!("Deployed default SDDM wallpaper to {} from {}", sddm_dir, ws));
            break;
        }
    }

    // Remove unwanted GNOME extensions that should never be active in Pulsar OS
    log("Removing unwanted GNOME extensions (places-menu, window-list)...");
    let _ = exec_cmd(&format!(
        "rm -rf {}/usr/share/gnome-shell/extensions/places-menu@gnome-shell-extensions.gcampax.github.com \
                {}/usr/share/gnome-shell/extensions/window-list@gnome-shell-extensions.gcampax.github.com \
                {}/usr/share/gnome-shell/extensions/search-light@icedman.github.com 2>/dev/null || true",
        new_root, new_root, new_root
    ));

    // Clean up live environment leftovers on target rootfs
    log("Cleaning up live environment leftovers on target rootfs...");
    let _ = fs::remove_file(format!("{}/etc/sddm.conf.d/autologin.conf", new_root));
    let _ = fs::remove_file(format!("{}/etc/pulsaros-live", new_root));
    let _ = fs::remove_file(format!("{}/run/pulsaros-force-blur-mode", new_root));
    let _ = fs::remove_file(format!("{}/etc/sudoers.d/live", new_root));

    // 8. Deploy boot kernels, recovery kernel, and align rEFInd
    progress(0.95, "Deploying OS & Recovery kernels to @/boot and aligning bootloader...");
    deploy_boot_and_recovery_kernels(&new_root, &btrfs_uuid, &log);

    // 9. Cleanup and sync
    progress(0.98, "Synchronizing disks and unmounting...");
    log("Syncing disks...");
    let _ = exec_cmd("sync");
    let _ = exec_cmd(&format!("umount -l {}", btrfs_mnt));

    progress(1.0, "Restoration complete!");
    log("System successfully restored.");
    Ok(())
}


/// Returned when there is no image on this computer; the UI recognises it to offer the alternatives.
pub(crate) const NO_LOCAL_IMAGE: &str = "no-local-image";
