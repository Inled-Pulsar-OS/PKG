//! Safe Rust bindings for **pulsar-uikit**, the Liquid Glass UI toolkit of Pulsar OS, built on its stable C API.
//!
//! ```no_run
//! use pulsar_uikit::*;
//!
//! fn main() -> Result<()> {
//!     let app = App::new("hello", Some("org.example.Hello"))?;
//!     let ui = VStack::new()?
//!         .spacing(12.0)
//!         .padding(24.0)
//!         .child(Label::new("Hello, Pulsar")?.style(TextStyle::Title1))
//!         .child(Button::new("Quit")?.prominent().on_click(|| { let _ = post(|| ()); }));
//!     let _window = app.window("Hello").size(360, 200).content(ui).build()?;
//!     std::process::exit(app.run());
//! }
//! ```
//!
//! # Ownership and threads
//! * Every UI type (`App`, `Window`, widgets, `State`, `Menu`) is `!Send` and `!Sync`: UI calls stay on the thread
//!   that created the [`App`]. The only cross-thread entry point is [`post`].
//! * Closures are `'static`, boxed, and owned by the widget they are attached to; they are dropped when the callback
//!   is replaced or the [`App`] is dropped. Share data with `Rc<RefCell<_>>` or [`State`].
//! * A widget handle is a cheap reference: dropping it does not remove the widget from the window.
//! * Programmatic setters (`set_text`, `set_on`, ...) never run the change callbacks; only user input does.
//!
//! The compiler enforces the thread rule:
//!
//! ```compile_fail
//! fn needs_send<T: Send>(_: T) {}
//! needs_send(pulsar_uikit::Label::new("x").unwrap());
//! ```
//!
//! The library must be installed (package `pulsar-uikit`) and found by `pkg-config uikit-c`.

mod app;
mod error;
mod ffi;
mod menu;
mod state;
mod widget;

pub use app::{abi_version, i18n, is_ui_thread, jelly, library_version, post, settings, theme, App, AppHandle, Appearance, Window, WindowBuilder};
pub use error::{Error, ErrorKind, Result};
pub use menu::{ItemId, Menu, MenuButton, Popover};
pub use pulsar_uikit_sys::{abi_compatible, Icon};
pub use state::{Bindable, Observer, State, StateValue};
pub use widget::*;
