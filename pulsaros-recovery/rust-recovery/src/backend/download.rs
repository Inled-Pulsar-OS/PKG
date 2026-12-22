//! Internet Recovery download: aria2c (segmented, resumable) or curl, with progress and SHA-256 check.
use super::host::log_msg;
use super::models::DownloadMsg;
use std::fs;
use std::process::Command;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::Sender;
use std::sync::Arc;
use std::time::{Duration, Instant};

pub(crate) const TMP_PART: &str = "/tmp/pulsaros-internet-recovery.squashfs.part";
pub(crate) const TMP_FINAL: &str = "/tmp/pulsaros-internet-recovery.squashfs";

/// Removes the partial and final files (used when the user cancels).
pub(crate) fn discard() {
    let _ = fs::remove_file(TMP_PART);
    let _ = fs::remove_file(format!("{}.aria2", TMP_PART));
    let _ = fs::remove_file(TMP_FINAL);
}

pub(crate) fn run(url: String, expected_size: u64, expected_hash: Option<String>, cancel: Arc<AtomicBool>, tx: Sender<DownloadMsg>) {
    log_msg(&format!("Starting Internet Recovery download from: {}", url));
    discard();

    let has_aria2c = Command::new("which").arg("aria2c").status().map(|s| s.success()).unwrap_or(false);
    let spawned = if has_aria2c {
        log_msg("Using aria2c (segmented download with resume)...");
        Command::new("aria2c")
            .args(["-c", "-x", "4", "-s", "4", "--connect-timeout=15", "--max-tries=5", "--dir=/tmp", "-o", "pulsaros-internet-recovery.squashfs.part", &url])
            .spawn()
    } else {
        log_msg("Using curl with range resume...");
        Command::new("curl")
            .args(["-C", "-", "-sSL", "--connect-timeout", "15", "--retry", "5", "--retry-connrefused", "-o", TMP_PART, &url])
            .spawn()
    };
    let mut child = match spawned {
        Ok(c) => c,
        Err(e) => {
            let _ = tx.send(DownloadMsg::Error(format!("Could not start the download: {}", e)));
            return;
        }
    };

    let mut last_size: u64 = 0;
    let mut last_time = Instant::now();
    loop {
        std::thread::sleep(Duration::from_millis(200));

        if cancel.load(Ordering::SeqCst) {
            log_msg("Download cancelled by the user.");
            let _ = child.kill();
            let _ = child.wait();
            discard();
            let _ = tx.send(DownloadMsg::Cancelled);
            return;
        }

        match child.try_wait() {
            Ok(Some(status)) => {
                if !status.success() {
                    let _ = tx.send(DownloadMsg::Error(format!("The download failed ({})", status)));
                    return;
                }
                let _ = fs::rename(TMP_PART, TMP_FINAL);
                let _ = tx.send(DownloadMsg::Verifying);
                let got = Command::new("sha256sum")
                    .arg(TMP_FINAL)
                    .output()
                    .ok()
                    .and_then(|o| String::from_utf8_lossy(&o.stdout).split_whitespace().next().map(|s| s.to_string()))
                    .unwrap_or_default();
                log_msg(&format!("SHA-256 of the downloaded image: {}", got));
                if let Some(expected) = expected_hash.as_deref().map(str::trim).filter(|h| !h.is_empty()) {
                    if !got.eq_ignore_ascii_case(expected) {
                        log_msg(&format!("SHA-256 mismatch. Got {}, expected {}", got, expected));
                        let _ = fs::remove_file(TMP_FINAL);
                        let _ = tx.send(DownloadMsg::Error(format!("Checksum mismatch.\nGot: {}\nExpected: {}", got, expected)));
                        return;
                    }
                }
                let _ = tx.send(DownloadMsg::Done);
                return;
            }
            Ok(None) => {
                let cur = fs::metadata(TMP_PART).map(|m| m.len()).unwrap_or(0);
                let elapsed = last_time.elapsed().as_secs_f64();
                if elapsed >= 0.3 {
                    let speed = (cur.saturating_sub(last_size) as f64 / 1_048_576.0) / elapsed;
                    let remaining = expected_size.saturating_sub(cur);
                    let eta_secs = if speed > 0.05 { ((remaining as f64 / 1_048_576.0) / speed) as u64 } else { 0 };
                    let fraction = if expected_size > 0 { (cur as f64 / expected_size as f64).clamp(0.0, 0.95) } else { 0.0 };
                    let _ = tx.send(DownloadMsg::Progress { downloaded: cur, total: expected_size, speed_mb_s: speed, fraction, eta_secs });
                    last_size = cur;
                    last_time = Instant::now();
                }
            }
            Err(e) => {
                let _ = tx.send(DownloadMsg::Error(format!("Error monitoring the download: {}", e)));
                return;
            }
        }
    }
}
