//! System snapshots: thin wrapper around `pulsaros-snapshot --device <partition>`.
use super::host::exec_cmd;

#[derive(Clone, Debug)]
pub(crate) struct Snapshot {
    pub id: String,
    pub date: String,
    pub reason: String,
    pub pinned: bool,
}

fn shell_quote(s: &str) -> String {
    format!("'{}'", s.replace('\'', "'\\''"))
}

fn run(dev: &str, args: &str) -> Result<String, String> {
    exec_cmd(&format!("pulsaros-snapshot --device {} {}", shell_quote(dev), args))
}

/// True when the snapshot tool exists in this recovery system.
pub(crate) fn tool_available() -> bool {
    std::process::Command::new("sh")
        .args(["-c", "command -v pulsaros-snapshot"])
        .output()
        .map(|o| o.status.success())
        .unwrap_or(false)
}

pub(crate) fn list(dev: &str) -> Result<Vec<Snapshot>, String> {
    let out = run(dev, "list --json")?;
    let v: serde_json::Value = serde_json::from_str(out.trim()).map_err(|e| format!("unreadable snapshot list: {}", e))?;
    Ok(v.as_array()
        .map(|a| {
            a.iter()
                .map(|s| Snapshot {
                    id: s["id"].as_str().unwrap_or("").to_string(),
                    date: s["date"].as_str().unwrap_or("").to_string(),
                    reason: s["reason"].as_str().unwrap_or("").to_string(),
                    pinned: s["pinned"].as_bool().unwrap_or(false),
                })
                .filter(|s| !s.id.is_empty())
                .collect()
        })
        .unwrap_or_default())
}

pub(crate) fn promote(dev: &str, id: &str) -> Result<String, String> {
    run(dev, &format!("promote {}", shell_quote(id)))
}

pub(crate) fn boot(dev: &str, id: &str) -> Result<String, String> {
    run(dev, &format!("boot {}", shell_quote(id)))
}
