//! Estilos globales de la aplicación.
pub(crate) const APP_CSS: &str = r#"
/* Transparent root over blurred Pulsar OS Tahoe wallpaper (OOTB style) */
window, window.background, .background {
    background-color: #f5f5f7;
    color: #1d1d1f;
}
.root-container {
    background-color: transparent;
    background: transparent;
    color: #1d1d1f;
}
window, .root-container, * {
    font-family: 'SF Pro Display', 'Inter', 'Cantarell', -apple-system, sans-serif;
}
.apple-box {
    background-color: #ffffff;
    border: 1px solid rgba(0, 0, 0, 0.08);
    border-radius: 16px;
    padding: 20px 26px;
    box-shadow: 0 24px 60px rgba(0, 0, 0, 0.28);
}
.welcome-title {
    font-size: 19px;
    font-weight: 700;
    color: #1d1d1f;
    margin-top: 2px;
    margin-bottom: 2px;
}
.welcome-subtitle {
    font-size: 12px;
    color: #6e6e73;
    margin-bottom: 10px;
}
.info-card {
    background-color: transparent;
    border: none;
    padding: 0px;
    margin-top: 4px;
    margin-bottom: 8px;
}
.info-card-text {
    font-size: 13px;
    color: #1d1d1f;
    line-height: 1.5;
}
.setting-label {
    font-size: 12px;
    font-weight: 600;
    color: #6e6e73;
    margin-bottom: 2px;
}
.badge-net-ok {
    color: #30d158;
    font-weight: 600;
    font-size: 12px;
}
.badge-net-warn {
    color: #ff9f0a;
    font-weight: 600;
    font-size: 12px;
}
.badge-net-err {
    color: #ff453a;
    font-weight: 600;
    font-size: 12px;
}
.wifi-badge-connected {
    background-color: rgba(48, 209, 88, 0.18);
    color: #30d158;
    border: 1px solid rgba(48, 209, 88, 0.4);
    border-radius: 6px;
    padding: 2px 8px;
    font-size: 11px;
    font-weight: bold;
}
.wifi-badge-security {
    background-color: rgba(0, 0, 0, 0.06);
    color: #6e6e73;
    border-radius: 4px;
    padding: 2px 6px;
    font-size: 10px;
    font-weight: 500;
}
.wifi-card-row {
    background-color: transparent;
    border: none;
    border-radius: 10px;
    padding: 8px 12px;
    transition: background-color 0.15s ease;
}
listbox > row:hover .wifi-card-row,
listboxrow:hover .wifi-card-row {
    background-color: rgba(0, 0, 0, 0.05);
}
listbox > row:selected .wifi-card-row,
listboxrow:selected .wifi-card-row {
    background-color: #0071e3;
}
.wifi-ssid-text {
    font-size: 14px;
    font-weight: 600;
    color: #1d1d1f;
}
.wifi-signal-text {
    font-size: 12px;
    color: #6e6e73;
}
.badge-demo {
    background-color: rgba(255, 159, 10, 0.18);
    color: #ff9f0a;
    border: 1px solid rgba(255, 159, 10, 0.4);
    border-radius: 6px;
    padding: 2px 8px;
    font-size: 11px;
    font-weight: bold;
}
/* Force completely transparent ListBox with clean seamless rows */
list, listview, listbox, .transparent-list, .content, .boxed-list {
    background-color: transparent;
    background: transparent;
    border: none;
    padding: 0;
    margin: 0;
}
listbox > row, listboxrow, row, .utility-item-row {
    background-color: transparent;
    background: transparent;
    border: none;
    padding: 0;
    margin: 0;
}
.utility-row-card {
    background-color: transparent;
    border: none;
    border-radius: 10px;
    padding: 6px 10px;
    transition: background-color 0.15s ease;
}
listbox > row:hover .utility-row-card,
listboxrow:hover .utility-row-card,
.utility-item-row:hover .utility-row-card {
    background-color: rgba(0, 0, 0, 0.05);
}
listbox > row:selected .utility-row-card,
listboxrow:selected .utility-row-card,
.utility-item-row:selected .utility-row-card {
    background-color: #0071e3;
}
.utility-title-lbl {
    font-size: 13px;
    font-weight: 600;
    color: #1d1d1f;
}
.utility-desc-lbl {
    font-size: 11.5px;
    color: #6e6e73;
    line-height: 1.3;
}
listbox > row:selected .utility-title-lbl,
listboxrow:selected .utility-title-lbl,
.utility-item-row:selected .utility-title-lbl {
    color: #ffffff;
}
listbox > row:selected .utility-desc-lbl,
listboxrow:selected .utility-desc-lbl,
.utility-item-row:selected .utility-desc-lbl {
    color: rgba(255, 255, 255, 0.92);
}
.suggested-action, button.suggested-action {
    background-color: #0071e3;
    color: #ffffff;
    border-radius: 9999px;
    font-weight: 500;
    padding: 5px 20px;
    min-height: 28px;
    border: none;
    font-size: 13px;
    box-shadow: none;
}
.suggested-action:hover, button.suggested-action:hover {
    background-color: #007bf5;
    color: #ffffff;
}
.suggested-action:active, button.suggested-action:active {
    background-color: #005bb5;
    color: #ffffff;
}
.suggested-action:disabled, button.suggested-action:disabled {
    background-color: #e5e5ea;
    color: #aeaeb2;
}
.secondary-action, button.secondary-action {
    background-color: #f2f2f7;
    color: #1d1d1f;
    border-radius: 9999px;
    font-weight: 500;
    padding: 5px 20px;
    min-height: 30px;
    border: 1px solid rgba(0, 0, 0, 0.10);
    font-size: 13px;
    box-shadow: none;
}
.secondary-action:hover, button.secondary-action:hover {
    background-color: #e5e5ea;
    border-color: rgba(0, 0, 0, 0.16);
    color: #1d1d1f;
}
.secondary-action:active, button.secondary-action:active {
    background-color: #d1d1d6;
    color: #1d1d1f;
}
.destructive-action, button.destructive-action {
    background-color: rgba(255, 59, 48, 0.12);
    color: #d70015;
    border-radius: 9999px;
    font-weight: 500;
    padding: 5px 20px;
    min-height: 30px;
    border: 1px solid rgba(255, 59, 48, 0.25);
    font-size: 13px;
    box-shadow: none;
}
.destructive-action:hover, button.destructive-action:hover {
    background-color: rgba(255, 59, 48, 0.20);
}
.shortcut-btn {
    background-color: #f2f2f7;
    color: #1d1d1f;
    border-radius: 8px;
    padding: 4px 10px;
    border: 1px solid rgba(0, 0, 0, 0.08);
    font-size: 11px;
}
.shortcut-btn:hover {
    background-color: #e5e5ea;
}
.progress-bar-thin {
    min-height: 8px;
    margin-top: 12px;
    margin-bottom: 12px;
}
.progress-bar-thin trough {
    min-height: 8px;
    border-radius: 9999px;
    background-color: #e5e5ea;
    border: none;
}
.progress-bar-thin progress {
    min-height: 8px;
    border-radius: 9999px;
    background-color: #0071e3;
    border: none;
}
.progress-text {
    font-size: 13px;
    color: #6e6e73;
}
.live-log-view {
    background-color: #121212;
    border: 1px solid #333333;
    border-radius: 8px;
    padding: 6px;
}
.live-log-text text {
    background-color: #121212;
    color: #30d158;
    font-family: 'JetBrains Mono', 'Fira Code', 'SF Mono', monospace;
    font-size: 11px;
}
.err-log-text text {
    background-color: #121212;
    color: #ff453a;
    font-family: 'JetBrains Mono', 'Fira Code', 'SF Mono', monospace;
    font-size: 11px;
}
.disk-card {
    background-color: #f5f5f7;
    border: 1px solid rgba(0, 0, 0, 0.08);
    border-radius: 12px;
    padding: 14px;
    min-width: 130px;
    margin: 6px;
    transition: all 0.15s ease;
}
.disk-card:hover {
    background-color: #ebebef;
}
.disk-card.selected {
    background-color: #eff6ff;
    border: 2px solid #0071e3;
}
.disk-card.encrypted {
    border: 1px dashed #d97706;
}
.disk-card.encrypted:hover {
    border: 1px solid #d97706;
    background-color: rgba(245, 158, 11, 0.10);
}
.badge-encrypted {
    background-color: rgba(245, 158, 11, 0.14);
    color: #b45309;
    border: 1px solid rgba(245, 158, 11, 0.35);
    border-radius: 6px;
    padding: 2px 8px;
    font-size: 10px;
    font-weight: bold;
}
.unlock-box {
    background-color: #f5f5f7;
    border: 1px solid rgba(0, 0, 0, 0.10);
    border-radius: 14px;
    padding: 18px 24px;
    min-width: 380px;
}
.bottom-power-btn {
    background-color: rgba(255, 255, 255, 0.16);
    color: #ffffff;
    border: 1px solid rgba(255, 255, 255, 0.28);
    border-radius: 20px;
    padding: 5px 16px;
    font-size: 12px;
    font-weight: 600;
    text-shadow: 0 1px 3px rgba(0, 0, 0, 0.35);
    transition: all 0.15s ease;
}
.bottom-power-btn:hover {
    background-color: rgba(255, 255, 255, 0.26);
    border-color: rgba(255, 255, 255, 0.42);
}
.keyboard-selector-box {
    background-color: rgba(255, 255, 255, 0.14);
    border: 1px solid rgba(255, 255, 255, 0.24);
    border-radius: 20px;
    padding: 3px 12px;
    transition: all 0.15s ease;
}
.keyboard-selector-box:hover {
    background-color: rgba(255, 255, 255, 0.24);
    border-color: rgba(255, 255, 255, 0.36);
}
.keyboard-dropdown,
.keyboard-dropdown button,
.keyboard-dropdown > button,
.keyboard-selector-box dropdown,
.keyboard-selector-box dropdown > button {
    background: transparent;
    background-color: transparent;
    border: none;
    box-shadow: none;
    outline: none;
    padding: 0px 4px;
    min-height: 20px;
    color: #ffffff;
    font-size: 12px;
    font-weight: 500;
}
.keyboard-dropdown button:hover,
.keyboard-dropdown > button:hover,
.keyboard-selector-box dropdown > button:hover {
    background: transparent;
    background-color: transparent;
    box-shadow: none;
}
.badge-driver {
    background-color: rgba(255, 159, 10, 0.2);
    color: #ff9f0a;
    border: 1px solid rgba(255, 159, 10, 0.4);
    border-radius: 6px;
    padding: 2px 6px;
    font-size: 11px;
    font-weight: 600;
}
.badge-app {
    background-color: rgba(0, 113, 227, 0.2);
    color: #2997ff;
    border: 1px solid rgba(0, 113, 227, 0.4);
    border-radius: 6px;
    padding: 2px 6px;
    font-size: 11px;
    font-weight: 600;
}
.badge-flatpak {
    background-color: rgba(191, 90, 242, 0.2);
    color: #bf5af2;
    border: 1px solid rgba(191, 90, 242, 0.4);
    border-radius: 6px;
    padding: 2px 6px;
    font-size: 11px;
    font-weight: 600;
}
.app-item-row {
    background-color: rgba(255, 255, 255, 0.04);
    border: 1px solid rgba(255, 255, 255, 0.06);
    border-radius: 8px;
    padding: 6px 12px;
    margin: 3px 0px;
}
.app-item-row:hover {
    background-color: rgba(255, 255, 255, 0.08);
}
/* Compact Transparent Top Menu Bar over blurred Pulsar OS background */
.apple-menu-bar {
    background-color: transparent;
    background: transparent;
    border-bottom: none;
    box-shadow: none;
    padding: 3px 14px;
    min-height: 26px;
}
.apple-menu-title {
    font-size: 12px;
    font-weight: 600;
    color: #ffffff;
    letter-spacing: -0.2px;
    text-shadow: 0 1px 4px rgba(0, 0, 0, 0.45);
}
.apple-menu-item {
    font-size: 12px;
    font-weight: 600;
    color: #ffffff;
    text-shadow: 0 1px 4px rgba(0, 0, 0, 0.45);
}
.apple-menu-btn,
.apple-menu-btn > button,
.apple-kb-btn,
.apple-kb-btn > button {
    background: transparent;
    background-color: transparent;
    border: none;
    border-radius: 6px;
    padding: 2px 7px;
    min-height: 22px;
    color: #ffffff;
    box-shadow: none;
    transition: background-color 0.15s ease;
}
.apple-menu-btn:hover,
.apple-kb-btn:hover {
    background: transparent;
    background-color: transparent;
}
.apple-menu-btn > button:hover,
.apple-kb-btn > button:hover {
    background-color: rgba(255, 255, 255, 0.16);
    color: #ffffff;
}
.apple-menu-btn:active {
    background-color: rgba(255, 255, 255, 0.24);
    color: #ffffff !important;
}
.apple-menu-clock {
    font-size: 12px;
    font-weight: 600;
    color: #ffffff;
    padding: 0 4px;
    text-shadow: 0 1px 4px rgba(0, 0, 0, 0.45);
}
.apple-menu-battery {
    font-size: 12px;
    font-weight: 600;
    color: #ffffff;
    text-shadow: 0 1px 4px rgba(0, 0, 0, 0.45);
}
/* QR Fountain Styling */
.qr-fountain-box {
    background-color: #18181b;
    border: 1px solid rgba(255, 255, 255, 0.12);
    border-radius: 12px;
    padding: 12px;
}
.speed-pill-btn {
    background-color: rgba(255, 255, 255, 0.08);
    border: 1px solid rgba(255, 255, 255, 0.15);
    border-radius: 16px;
    padding: 3px 12px;
    font-size: 11px;
    color: #c7c7cc;
}
.speed-pill-btn:hover {
    background-color: rgba(255, 255, 255, 0.15);
    color: #ffffff;
}
.speed-pill-btn:active,
.speed-pill-btn.active {
    background-color: #0071e3;
    border-color: #0071e3;
    color: #ffffff !important;
}
button:active {
    color: #ffffff !important;
}
popover,
popover.background {
    background: transparent;
    background-color: transparent;
    border: none;
    box-shadow: none;
}
popover > contents {
    background-color: rgba(255, 255, 255, 0.96);
    color: #1d1d1f;
    border-radius: 12px;
    border: 1px solid rgba(0, 0, 0, 0.10);
    padding: 6px;
    box-shadow: 0 8px 24px rgba(0, 0, 0, 0.22);
}
popover label {
    color: #1d1d1f;
    text-shadow: none;
}
"#;
