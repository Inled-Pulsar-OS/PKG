//! Application stylesheet. One palette, one radius, one button shape.
pub(crate) const CSS: &str = r#"
window, window.background { background-color: #f5f5f7; color: #1d1d1f; }
* { font-family: 'SF Pro Display', 'Inter', 'Cantarell', sans-serif; }
.root-container { background: transparent; }

/* card that holds the pages */
.card {
    background-color: #ffffff;
    border: 1px solid rgba(0,0,0,0.08);
    border-radius: 16px;
    box-shadow: 0 24px 60px rgba(0,0,0,0.28);
}
.page { padding: 22px 26px 20px 26px; }
.page-title { font-size: 20px; font-weight: 700; color: #1d1d1f; }
.page-subtitle { font-size: 13px; color: #6e6e73; margin-top: 3px; }
.row-title { font-size: 13px; font-weight: 600; color: #1d1d1f; }
.row-sub { font-size: 12px; color: #6e6e73; }
.group-title { font-size: 11px; font-weight: 700; color: #86868b; margin: 8px 4px 2px 4px; }
.hint { font-size: 12px; color: #6e6e73; }
.ok { color: #1f9d55; font-weight: 600; font-size: 12px; }
.warn { color: #b26a00; font-weight: 600; font-size: 12px; }
.err { color: #d70015; font-weight: 600; font-size: 12px; }

/* lists */
list.group, .group {
    background-color: #fafafa;
    border: 1px solid rgba(0,0,0,0.08);
    border-radius: 10px;
}
list.group > row { background: transparent; border-bottom: 1px solid rgba(0,0,0,0.06); padding: 0; }
list.group > row:last-child { border-bottom: none; }
list.group > row.group-header, list.group > row.group-header:hover { background: transparent; }
list.group > row:hover { background-color: rgba(0,0,0,0.04); }
list.group > row:selected { background-color: #0071e3; }
list.group > row:selected label { color: #ffffff; }
.row-box { padding: 9px 12px; }

/* buttons */
button.suggested-action, button.secondary-action, button.destructive-action {
    border-radius: 9999px; padding: 4px 18px; min-height: 28px; font-size: 13px; font-weight: 500; box-shadow: none;
}
button.suggested-action { background: #0071e3; color: #ffffff; border: none; }
button.suggested-action:hover { background: #007bf5; }
button.suggested-action:disabled { background: #e5e5ea; color: #aeaeb2; }
button.secondary-action { background: #f2f2f7; color: #1d1d1f; border: 1px solid rgba(0,0,0,0.10); }
button.secondary-action:hover { background: #e8e8ed; }
button.destructive-action { background: #d70015; color: #ffffff; border: none; }
button.chip { border-radius: 9999px; padding: 1px 10px; min-height: 22px; font-size: 12px; background: #f2f2f7; border: none; color: #1d1d1f; }
button.chip:hover { background: #e5e5ea; }

.progress-bar-thin trough { min-height: 6px; border-radius: 3px; background-color: #e5e5ea; }
.progress-bar-thin progress { min-height: 6px; border-radius: 3px; background-color: #0071e3; }

.log-view, .log-view text { background-color: #1c1c1e; color: #e5e5ea; font-family: monospace; font-size: 11px; }
scrolledwindow.log-view { border-radius: 10px; }

.badge { font-size: 10px; font-weight: 700; border-radius: 5px; padding: 1px 6px; background: rgba(0,0,0,0.06); color: #6e6e73; }
.badge-locked { background: rgba(255,159,10,0.18); color: #b26a00; }

/* top bar over the wallpaper */
.menu-bar { background: transparent; padding: 3px 14px; min-height: 26px; }
.menu-title, .menu-item, .menu-clock { font-size: 12px; font-weight: 600; color: #ffffff; text-shadow: 0 1px 4px rgba(0,0,0,0.45); }
.menu-btn, .menu-btn > button {
    background: transparent; border: none; border-radius: 6px; padding: 2px 7px; min-height: 22px; color: #ffffff; box-shadow: none;
}
.menu-btn > button:hover { background-color: rgba(255,255,255,0.16); }

popover > contents {
    background-color: rgba(255,255,255,0.96); color: #1d1d1f; border-radius: 12px;
    border: 1px solid rgba(0,0,0,0.10); padding: 6px; box-shadow: 0 8px 24px rgba(0,0,0,0.22);
}
popover label { color: #1d1d1f; text-shadow: none; }

/* QR share */
.qr-box { background-color: #18181b; border-radius: 12px; padding: 12px; }
button.pill { border-radius: 16px; padding: 2px 12px; font-size: 12px; background: #f2f2f7; border: none; color: #1d1d1f; }
button.pill.active { background: #0071e3; color: #ffffff; }
"#;
