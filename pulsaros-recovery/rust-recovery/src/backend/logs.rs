//! Collecting and sharing installation logs.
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

pub(crate) fn open_system_logs(part_path: Option<&str>) {
    log_msg("Opening Pulsar OS logs directory...");
    let _ = fs::create_dir_all("/var/log/pulsaros");

    if let Some(part) = part_path {
        let log_mnt = "/tmp/pulsar_log_root";
        let _ = fs::create_dir_all(log_mnt);
        log_msg(&format!("Mounting installed system from {} to inspect logs at {}...", part, log_mnt));
        let _ = exec_cmd(&format!("mountpoint -q {} || mount -t btrfs -o ro,subvol=@ {} {} 2>/dev/null || true", log_mnt, part, log_mnt));

        let installed_pulsar_logs = format!("{}/var/log/pulsaros", log_mnt);
        if Path::new(&installed_pulsar_logs).exists() {
            let target_link = "/var/log/pulsaros/installed_system_logs";
            let _ = exec_cmd(&format!("rm -f {} 2>/dev/null; ln -sf {} {} 2>/dev/null || true", target_link, installed_pulsar_logs, target_link));
        }
        let installed_var_log = format!("{}/var/log", log_mnt);
        if Path::new(&installed_var_log).exists() {
            let target_link = "/var/log/pulsaros/installed_var_log";
            let _ = exec_cmd(&format!("rm -f {} 2>/dev/null; ln -sf {} {} 2>/dev/null || true", target_link, installed_var_log, target_link));
        }
    }

    let fm_cmd = "nautilus /var/log/pulsaros || gio open /var/log/pulsaros || thunar /var/log/pulsaros || pcmanfm /var/log/pulsaros || xdg-open /var/log/pulsaros || gnome-text-editor /var/log/pulsaros/installer.log";
    let user_run_cmd = r#"
        REAL_USER="${SUDO_USER:-${PKEXEC_UID}}"
        if [ -n "$REAL_USER" ] && [ "$REAL_USER" != "root" ] && ! id -u "$REAL_USER" >/dev/null 2>&1; then
            REAL_USER=$(id -un "$REAL_USER" 2>/dev/null || echo "")
        fi
        if [ -z "$REAL_USER" ] || [ "$REAL_USER" = "root" ]; then
            for u_dir in /run/user/[1-9]*; do
                if [ -d "$u_dir" ]; then
                    u_uid=$(basename "$u_dir")
                    REAL_USER=$(id -un "$u_uid" 2>/dev/null || echo "")
                    [ -n "$REAL_USER" ] && break
                fi
            done
        fi
        [ -z "$REAL_USER" ] && [ -d /home/live ] && REAL_USER="live"
        xhost +local: >/dev/null 2>&1 || true
        chmod -R 755 /var/log/pulsaros 2>/dev/null || true
        if [ -n "$REAL_USER" ] && [ "$REAL_USER" != "root" ]; then
            U_UID=$(id -u "$REAL_USER" 2>/dev/null || echo "1000")
            U_HOME=$(eval echo "~$REAL_USER")
            export HOME="$U_HOME"
            export USER="$REAL_USER"
            export LOGNAME="$REAL_USER"
            [ -d "/run/user/$U_UID" ] && export XDG_RUNTIME_DIR="/run/user/$U_UID"
            [ -S "/run/user/$U_UID/bus" ] && export DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$U_UID/bus"
            sudo -u "$REAL_USER" env HOME="$HOME" USER="$USER" LOGNAME="$LOGNAME" DISPLAY="${DISPLAY:-:0}" WAYLAND_DISPLAY="$WAYLAND_DISPLAY" XDG_RUNTIME_DIR="$XDG_RUNTIME_DIR" DBUS_SESSION_BUS_ADDRESS="$DBUS_SESSION_BUS_ADDRESS" bash -c "__FM_CMD__"
        else
            bash -c "__FM_CMD__"
        fi
    "#;
    let full_script = user_run_cmd.replace("__FM_CMD__", fm_cmd);
    let spawned = Command::new("bash")
        .arg("-c")
        .arg(full_script)
        .spawn();

    if spawned.is_err() {
        let _ = launch_terminal_with_command("Pulsar OS Logs", "echo === Pulsar OS Logs ===; ls -la /var/log/pulsaros; echo; bash");
    }
}

pub(crate) fn collect_installation_logs(part_path: Option<&str>) -> String {
    let mut out = String::new();

    out.push_str("═══════════════════════════════════════════════════════════════════════════════\n");
    out.push_str("              PULSAR OS — REGISTROS DE INSTALACIÓN Y RECUPERACIÓN              \n");
    out.push_str("═══════════════════════════════════════════════════════════════════════════════\n\n");

    let mut found_any = false;

    // 1. Live Recovery Log (/tmp/pulsaros-recovery.log)
    if let Ok(c) = fs::read_to_string("/tmp/pulsaros-recovery.log") {
        if !c.trim().is_empty() {
            found_any = true;
            out.push_str("── [1] Registro del Asistente de Recuperación (/tmp/pulsaros-recovery.log) ──\n");
            out.push_str(&c);
            out.push_str("\n\n");
        }
    }

    // 2. Local /var/log/pulsaros/installer.log
    for p in &[
        "/var/log/pulsaros/installer.log",
        "/var/log/pulsaros/recovery.log",
        "/tmp/pulsaros-installation-log.txt",
    ] {
        if let Ok(c) = fs::read_to_string(p) {
            if !c.trim().is_empty() {
                found_any = true;
                out.push_str(&format!("── [2] Registro de Instalador Local ({}) ──\n", p));
                out.push_str(&c);
                out.push_str("\n\n");
            }
        }
    }

    // 3. Calamares logs if present
    for path in &[
        "/var/log/Calamares.log",
        "/root/.cache/calamares/calamares.log",
        "/home/live/.cache/calamares/calamares.log",
    ] {
        if let Ok(c) = fs::read_to_string(path) {
            if !c.trim().is_empty() {
                found_any = true;
                out.push_str(&format!("── [3] Registro de Calamares ({}) ──\n", path));
                let lines: Vec<&str> = c.lines().collect();
                if lines.len() > 1500 {
                    out.push_str(&format!("... [Mostrando las últimas 1500 líneas de {}] ...\n", lines.len()));
                    out.push_str(&lines[lines.len() - 1500..].join("\n"));
                } else {
                    out.push_str(&c);
                }
                out.push_str("\n\n");
                break;
            }
        }
    }

    // 4. Target system partition logs
    let target_dev = part_path.map(|p| p.to_string()).or_else(|| {
        let unlocked = find_encrypted_targets().into_iter().find(|e| e.is_unlocked);
        if let Some(u) = unlocked {
            Some(format!("/dev/mapper/{}", u.mapper_name))
        } else {
            find_btrfs_targets().first().map(|t| t.part_path.clone())
        }
    });

    if let Some(part) = target_dev {
        let log_mnt = "/tmp/pulsar_log_root";
        let _ = fs::create_dir_all(log_mnt);
        let _ = exec_cmd(&format!("mountpoint -q {} || mount -t btrfs -o ro,subvol=@ {} {} 2>/dev/null || true", log_mnt, part, log_mnt));

        let candidate_target_logs = [
            (format!("{}/var/log/pulsaros/installer.log", log_mnt), "Instalador en Disco Objetivo"),
            (format!("{}/var/log/pulsaros/recovery.log", log_mnt), "Recuperación en Disco Objetivo"),
            (format!("{}/var/log/Calamares.log", log_mnt), "Calamares en Disco Objetivo"),
            (format!("{}/var/log/pacman.log", log_mnt), "Historial Pacman en Disco Objetivo"),
        ];

        for (tpath, label) in &candidate_target_logs {
            if let Ok(c) = fs::read_to_string(tpath) {
                if !c.trim().is_empty() {
                    found_any = true;
                    out.push_str(&format!("── [4] {} ({}) ──\n", label, tpath));
                    let lines: Vec<&str> = c.lines().collect();
                    if lines.len() > 1000 {
                        out.push_str(&format!("... [Mostrando las últimas 1000 líneas de {}] ...\n", lines.len()));
                        out.push_str(&lines[lines.len() - 1000..].join("\n"));
                    } else {
                        out.push_str(&c);
                    }
                    out.push_str("\n\n");
                }
            }
        }
    }

    if !found_any {
        if let Ok(journal) = exec_cmd("journalctl -n 250 --no-pager 2>/dev/null") {
            out.push_str("── [5] Registro del Diario del Sistema (journalctl) ──\n");
            out.push_str(&journal);
        } else {
            out.push_str("No se han encontrado archivos de registro previos en /var/log/pulsaros ni en /tmp.\n");
        }
    }

    out
}

pub(crate) fn generate_qr_code_image(text: &str) -> Result<String, String> {
    let qr_png = "/tmp/pulsaros_log_qr.png";
    let _ = fs::remove_file(qr_png);

    let payload = if text.len() > 1600 {
        let lines: Vec<&str> = text.lines().collect();
        let mut chunk = String::new();
        chunk.push_str("=== PULSAR OS RESUMEN REGISTROS ===\n");
        let head_count = 8.min(lines.len());
        let head = lines[..head_count].join("\n");
        chunk.push_str(&head);
        chunk.push_str("\n\n... [Log truncado para código QR. Registro completo vía FlyDrop] ...\n\n");
        let tail_count = 30.min(lines.len());
        let tail = lines[lines.len() - tail_count..].join("\n");
        chunk.push_str(&tail);
        if chunk.len() > 1600 {
            chunk.truncate(1600);
        }
        chunk
    } else {
        text.to_string()
    };

    let status = Command::new("qrencode")
        .args(&["-s", "6", "-m", "2", "-l", "M", "-o", qr_png, &payload])
        .status()
        .map_err(|e| format!("Error al ejecutar qrencode: {}", e))?;

    if status.success() && Path::new(qr_png).exists() {
        Ok(qr_png.to_string())
    } else {
        Err("qrencode no pudo generar la imagen del código QR.".to_string())
    }
}

pub(crate) fn send_logs_via_flydrop(log_text: &str) -> Result<(), String> {
    let log_file = "/tmp/pulsaros-installation-log.txt";
    fs::write(log_file, log_text).map_err(|e| format!("Failed to save temporary log file: {}", e))?;
    let _ = Command::new("chmod").args(&["666", log_file]).status();

    let is_installed = Command::new("which").arg("flydrop").status().map(|s| s.success()).unwrap_or(false);
    if !is_installed && !Path::new("/usr/bin/flydrop").exists() {
        return Err("FlyDrop is not installed on this system.".to_string());
    }

    let mut cmd = if let Ok(sudo_user) = std::env::var("SUDO_USER") {
        if !sudo_user.is_empty() && sudo_user != "root" {
            let mut c = Command::new("sudo");
            c.args(&["-u", &sudo_user, "-E", "flydrop", "send", log_file]);
            c
        } else {
            let mut c = Command::new("flydrop");
            c.args(&["send", log_file]);
            c
        }
    } else {
        let mut c = Command::new("flydrop");
        c.args(&["send", log_file]);
        c
    };

    cmd.spawn()
        .map_err(|e| format!("Failed to launch FlyDrop: {}", e))?;

    Ok(())
}

