//! Launchers for the recovery tools (terminals).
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

pub(crate) fn launch_terminal_with_command(title: &str, command: &str) -> Result<(), String> {
    let wrapped = format!(
        "trap 'kill 0 2>/dev/null; exit 0' HUP INT TERM; {}; exit 0",
        command
    );

    let lx_cmd = format!("bash -c '{}'", wrapped.replace('\'', "'\\''"));
    let candidates: [(&str, Vec<&str>); 7] = [
        ("lxterminal", vec!["-t", title, "-e", &lx_cmd]),
        ("gnome-terminal", vec!["--title", title, "--", "bash", "-c", &wrapped]),
        ("ptyxis", vec!["--title", title, "--", "bash", "-c", &wrapped]),
        ("xterm", vec!["-title", title, "-bg", "#18181b", "-fg", "#ffffff", "-fa", "Monospace", "-fs", "11", "-geometry", "110x32", "-e", "bash", "-c", &wrapped]),
        ("alacritty", vec!["-t", title, "-e", "bash", "-c", &wrapped]),
        ("konsole", vec!["--title", title, "-e", "bash", "-c", &wrapped]),
        ("x-terminal-emulator", vec!["-e", "bash", "-c", &wrapped]),
    ];

    for (term, args) in &candidates {
        if Command::new("which").arg(term).status().map(|s| s.success()).unwrap_or(false) {
            match Command::new(term).args(args).spawn() {
                Ok(_) => {
                    log_msg(&format!("Terminal launched successfully using {}", term));
                    return Ok(());
                }
                Err(e) => {
                    log_msg(&format!("Failed launching {}: {}", term, e));
                }
            }
        }
    }

    // Direct fallback if 'which' failed
    for term in &["xterm", "gnome-terminal", "ptyxis", "x-terminal-emulator"] {
        if let Ok(_) = Command::new(term).arg("-e").arg(&format!("bash -c '{}'", wrapped)).spawn() {
            log_msg(&format!("Terminal launched using direct fallback {}", term));
            return Ok(());
        }
    }

    Err("Could not launch any terminal emulator (tried gnome-terminal, ptyxis, xterm, alacritty, konsole)".to_string())
}

pub(crate) fn launch_chroot_terminal(part_path: &str) -> Result<(), String> {
    if crate::backend::demo::is_demo_mode() {
        log_msg("[DEMO] Opening simulation terminal for chroot...");
        return launch_terminal_with_command(
            "Pulsar OS Chroot (DEMO MODE)",
            "echo '=== Pulsar OS Chroot (DEMO MODE) ==='; echo 'Root filesystem mounted at /mnt/pulsar (simulated).'; echo; bash",
        );
    }

    let mnt_root = mount_chroot_environment(part_path)?;
    log_msg(&format!("Spawning root terminal inside chroot at {}...", mnt_root));

    let sudo_cmd = if is_root() { "chroot /mnt/pulsar /bin/bash" } else { "sudo chroot /mnt/pulsar /bin/bash" };
    launch_terminal_with_command("Pulsar OS Chroot (Root Console)", sudo_cmd)
}

