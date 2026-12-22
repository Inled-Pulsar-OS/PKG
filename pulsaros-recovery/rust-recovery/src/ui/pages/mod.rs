//! One module per screen. Each exposes `build(&Shared) -> gtk4::Widget`.
pub(crate) mod apps;
pub(crate) mod browser;
pub(crate) mod internet;
pub(crate) mod logs;
pub(crate) mod no_image;
pub(crate) mod progress;
pub(crate) mod rescue;
pub(crate) mod share;
pub(crate) mod snapshots;
pub(crate) mod target;
pub(crate) mod unlock;
pub(crate) mod usb;
pub(crate) mod utilities;
pub(crate) mod wifi;
