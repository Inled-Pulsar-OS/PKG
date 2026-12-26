//! The application, windows, dialogs, theme, settings and cross-thread posting.

use std::ffi::c_char;
use std::marker::PhantomData;
use std::ptr::NonNull;
use std::rc::{Rc, Weak};

use pulsar_uikit_sys as sys;

use crate::error::{check, created, Error, ErrorKind, Result};
use crate::ffi::{self, cstring, string_from};
use crate::widget::{Color, Widget};

/// The one application object. Creating it makes the calling thread the UI thread; every other UI type is `!Send`,
/// so the compiler keeps UI calls on that thread. Dropping the `App` releases windows and all pending callbacks;
/// widget handles that outlive it become inert (their methods return [`ErrorKind::NoApp`]).
pub struct App {
    inner: Rc<AppInner>,
}

struct AppInner {
    raw: NonNull<sys::UikitApp>,
}

impl Drop for AppInner {
    fn drop(&mut self) {
        // SAFETY: created by uikit_app_new and freed exactly once, on the UI thread (Rc keeps this type !Send).
        unsafe { sys::uikit_app_free(self.raw.as_ptr()) }
    }
}

/// A weak, cloneable reference to the [`App`] for use inside `'static` closures (quit from a button, run something
/// later). Its methods return [`ErrorKind::NoApp`] once the `App` has been dropped.
#[derive(Clone)]
pub struct AppHandle(Weak<AppInner>);

impl AppHandle {
    fn with<T>(&self, f: impl FnOnce(*mut sys::UikitApp) -> Result<T>) -> Result<T> {
        match self.0.upgrade() {
            Some(inner) => f(inner.raw.as_ptr()),
            None => Err(Error::new(ErrorKind::NoApp, "the App was dropped")),
        }
    }
    /// Asks the loop to end with `exit_code`.
    pub fn quit(&self, exit_code: i32) -> Result<()> {
        self.with(|app| check(unsafe { sys::uikit_app_quit(app, exit_code) }))
    }
    /// Runs `f` once after `seconds`.
    pub fn after(&self, seconds: f64, f: impl FnOnce() + 'static) -> Result<()> {
        self.with(|_| after(seconds, f))
    }
}

fn after(seconds: f64, f: impl FnOnce() + 'static) -> Result<()> {
    let mut slot = Some(f);
    let (cb, ud, destroy) = ffi::void(move || {
        if let Some(f) = slot.take() {
            f();
        }
    });
    check(unsafe { sys::uikit_after(seconds, cb, ud, destroy) })
}

/// Light, dark, or follow the desktop.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Appearance {
    System,
    Light,
    Dark,
}

impl App {
    /// Creates the application. `name` picks the settings directory (`~/.config/uikit/<name>/`); `desktop_id` is the
    /// reverse-DNS id of the app's .desktop file.
    ///
    /// Fails with [`ErrorKind::NoDisplay`] when there is no display, [`ErrorKind::AppExists`] if one exists, or
    /// [`ErrorKind::AbiMismatch`] when the installed libuikit_c is older than this crate expects.
    pub fn new(name: &str, desktop_id: Option<&str>) -> Result<App> {
        if !crate::abi_compatible() {
            let v = unsafe { sys::uikit_c_abi_version() };
            return Err(Error::new(
                ErrorKind::AbiMismatch,
                format!("libuikit_c has C ABI {}.{}, this crate needs {}.{} or a newer minor of the same major", v >> 16, v & 0xFFFF, sys::ABI.0, sys::ABI.1),
            ));
        }
        let n = cstring(name);
        let d = desktop_id.map(cstring);
        let raw = unsafe { sys::uikit_app_new(n.as_ptr(), d.as_ref().map_or(std::ptr::null(), |d| d.as_ptr())) };
        Ok(App { inner: Rc::new(AppInner { raw: created(raw)? }) })
    }

    pub(crate) fn as_ptr(&self) -> *mut sys::UikitApp {
        self.inner.raw.as_ptr()
    }

    /// A weak handle for closures.
    pub fn handle(&self) -> AppHandle {
        AppHandle(Rc::downgrade(&self.inner))
    }

    /// Starts building a window.
    pub fn window(&self, title: &str) -> WindowBuilder<'_> {
        WindowBuilder { app: self, title: title.to_owned(), width: 800, height: 600, min: (320, 200), flags: sys::UIKIT_WINDOW_RESIZABLE, autosave: None, content: None }
    }

    /// Runs the event loop until the last window closes or [`quit`](App::quit); returns the exit code.
    pub fn run(&self) -> i32 {
        unsafe { sys::uikit_app_run(self.as_ptr()) }
    }

    /// Asks the loop to end with `exit_code`.
    pub fn quit(&self, exit_code: i32) -> Result<()> {
        check(unsafe { sys::uikit_app_quit(self.as_ptr(), exit_code) })
    }

    /// Keeps the loop running after the last window closes (tray apps).
    pub fn set_keep_alive(&self, keep_alive: bool) -> Result<()> {
        check(unsafe { sys::uikit_app_set_keep_alive(self.as_ptr(), keep_alive) })
    }

    /// Runs `f` once after `seconds`.
    pub fn after(&self, seconds: f64, f: impl FnOnce() + 'static) -> Result<()> {
        after(seconds, f)
    }

    /// Shows a non-modal alert with one button per entry of `buttons`; `done(index)` runs once with the pressed
    /// button (or -1 when the window was closed another way).
    pub fn alert(&self, parent: Option<&Window>, title: &str, message: &str, buttons: &[&str], default_button: i32, destructive_button: i32, done: impl FnOnce(i32) + 'static) -> Result<()> {
        let (t, m) = (cstring(title), cstring(message));
        let owned: Vec<_> = buttons.iter().map(|b| cstring(b)).collect();
        let ptrs: Vec<*const c_char> = owned.iter().map(|c| c.as_ptr()).collect();
        let mut slot = Some(done);
        let (cb, ud, destroy) = ffi::integer(move |i| {
            if let Some(f) = slot.take() {
                f(i);
            }
        });
        check(unsafe {
            sys::uikit_dialog_show(parent.map_or(std::ptr::null_mut(), |w| w.as_ptr()), t.as_ptr(), m.as_ptr(), ptrs.as_ptr(), ptrs.len(), default_button, destructive_button, cb, ud, destroy)
        })
    }

    /// Opens the file chooser; `done(paths)` gets the chosen files (empty when cancelled). `filters` are
    /// `(name, "png;jpg")` pairs.
    pub fn open_files(&self, parent: Option<&Window>, filters: &[(&str, &str)], multiple: bool, done: impl FnOnce(Vec<String>) + 'static) -> Result<()> {
        let owned: Vec<_> = filters.iter().map(|(n, p)| (cstring(n), cstring(p))).collect();
        let raw: Vec<sys::UikitFileFilter> = owned.iter().map(|(n, p)| sys::UikitFileFilter { name: n.as_ptr(), pattern: p.as_ptr() }).collect();
        let mut slot = Some(done);
        let (cb, ud, destroy) = ffi::paths(move |v| {
            if let Some(f) = slot.take() {
                f(v);
            }
        });
        check(unsafe { sys::uikit_open_files(parent.map_or(std::ptr::null_mut(), |w| w.as_ptr()), raw.as_ptr(), raw.len(), multiple, cb, ud, destroy) })
    }

    /// Opens the folder chooser.
    pub fn open_folder(&self, parent: Option<&Window>, done: impl FnOnce(Vec<String>) + 'static) -> Result<()> {
        let mut slot = Some(done);
        let (cb, ud, destroy) = ffi::paths(move |v| {
            if let Some(f) = slot.take() {
                f(v);
            }
        });
        check(unsafe { sys::uikit_open_folder(parent.map_or(std::ptr::null_mut(), |w| w.as_ptr()), cb, ud, destroy) })
    }
}

impl std::fmt::Debug for App {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str("App")
    }
}

/// Runs `f` on the UI thread at the next loop iteration. The only function of the crate that may be called from any
/// thread; the closure must be `Send` because it crosses threads.
pub fn post(f: impl FnOnce() + Send + 'static) -> Result<()> {
    let (cb, ud, destroy) = ffi::void_send(f);
    check(unsafe { sys::uikit_post(cb, ud, destroy) })
}

/// True when called from the UI thread of the current app.
pub fn is_ui_thread() -> bool {
    unsafe { sys::uikit_is_ui_thread() }
}

/// The version of the pulsar-uikit release that provides the library, e.g. `"0.5.0"`.
pub fn library_version() -> String {
    unsafe { string_from(sys::uikit_version_string()) }
}

/// `(major, minor)` of the C ABI of the loaded library.
pub fn abi_version() -> (u32, u32) {
    let v = unsafe { sys::uikit_c_abi_version() };
    (v >> 16, v & 0xFFFF)
}

// --- windows ------------------------------------------------------------------------------------------------------------
/// Builder for a [`Window`].
pub struct WindowBuilder<'a> {
    app: &'a App,
    title: String,
    width: i32,
    height: i32,
    min: (i32, i32),
    flags: u32,
    autosave: Option<String>,
    content: Option<Widget>,
}

impl<'a> WindowBuilder<'a> {
    pub fn size(mut self, width: i32, height: i32) -> Self {
        self.width = width;
        self.height = height;
        self
    }
    pub fn min_size(mut self, width: i32, height: i32) -> Self {
        self.min = (width, height);
        self
    }
    pub fn resizable(mut self, resizable: bool) -> Self {
        if resizable { self.flags |= sys::UIKIT_WINDOW_RESIZABLE } else { self.flags &= !sys::UIKIT_WINDOW_RESIZABLE }
        self
    }
    /// A title-bar-less rounded dialog window: you provide the buttons.
    pub fn dialog(mut self) -> Self {
        self.flags |= sys::UIKIT_WINDOW_DIALOG;
        self
    }
    pub fn initially_hidden(mut self) -> Self {
        self.flags |= sys::UIKIT_WINDOW_INITIALLY_HIDDEN;
        self
    }
    /// Remember size and maximized state under `name`.
    pub fn autosave(mut self, name: &str) -> Self {
        self.autosave = Some(name.to_owned());
        self
    }
    /// The window's root widget.
    pub fn content(mut self, content: impl Into<Widget>) -> Self {
        self.content = Some(content.into());
        self
    }
    /// Creates the window.
    pub fn build(self) -> Result<Window> {
        let title = cstring(&self.title);
        let autosave = self.autosave.as_deref().map(cstring);
        let mut o = unsafe { std::mem::zeroed::<sys::UikitWindowOptions>() };
        unsafe { sys::uikit_window_options_init(&mut o) };
        o.flags = self.flags;
        o.title = title.as_ptr();
        o.width = self.width;
        o.height = self.height;
        o.min_width = self.min.0;
        o.min_height = self.min.1;
        if let Some(a) = &autosave {
            o.autosave_name = a.as_ptr();
        }
        let raw = created(unsafe { sys::uikit_window_new(self.app.as_ptr(), &o) })?;
        let window = Window { raw, _ui_thread: PhantomData };
        if let Some(c) = &self.content {
            window.set_content(c)?;
        }
        Ok(window)
    }
}

/// A top-level window. Dropping the handle does not close the window: it lives until the user closes it or you call
/// [`close`](Window::close).
pub struct Window {
    raw: NonNull<sys::UikitWindow>,
    _ui_thread: PhantomData<*const ()>,
}

impl Window {
    pub(crate) fn as_ptr(&self) -> *mut sys::UikitWindow {
        self.raw.as_ptr()
    }
    pub fn set_content(&self, content: impl AsRef<Widget>) -> Result<()> {
        check(unsafe { sys::uikit_window_set_content(self.as_ptr(), content.as_ref().as_ptr()) })
    }
    pub fn set_toolbar(&self, toolbar: impl AsRef<Widget>) -> Result<()> {
        check(unsafe { sys::uikit_window_set_toolbar(self.as_ptr(), toolbar.as_ref().as_ptr()) })
    }
    pub fn set_title(&self, title: &str) -> Result<()> {
        let c = cstring(title);
        check(unsafe { sys::uikit_window_set_title(self.as_ptr(), c.as_ptr()) })
    }
    pub fn title(&self) -> Result<String> {
        let mut p: *const c_char = std::ptr::null();
        check(unsafe { sys::uikit_window_get_title(self.as_ptr(), &mut p) })?;
        Ok(unsafe { string_from(p) })
    }
    pub fn set_size(&self, width: f32, height: f32) -> Result<()> {
        check(unsafe { sys::uikit_window_set_size(self.as_ptr(), width, height) })
    }
    pub fn size(&self) -> Result<(f32, f32)> {
        let (mut w, mut h) = (0.0, 0.0);
        check(unsafe { sys::uikit_window_get_size(self.as_ptr(), &mut w, &mut h) })?;
        Ok((w, h))
    }
    pub fn show(&self) -> Result<()> {
        check(unsafe { sys::uikit_window_show(self.as_ptr()) })
    }
    pub fn hide(&self) -> Result<()> {
        check(unsafe { sys::uikit_window_hide(self.as_ptr()) })
    }
    pub fn raise(&self) -> Result<()> {
        check(unsafe { sys::uikit_window_raise(self.as_ptr()) })
    }
    pub fn close(&self) -> Result<()> {
        check(unsafe { sys::uikit_window_close(self.as_ptr()) })
    }
    pub fn set_fullscreen(&self, fullscreen: bool) -> Result<()> {
        check(unsafe { sys::uikit_window_set_fullscreen(self.as_ptr(), fullscreen) })
    }
    pub fn is_open(&self) -> bool {
        unsafe { sys::uikit_window_is_open(self.as_ptr()) }
    }
    /// `f()` runs when the user asks to close the window; return `false` to veto.
    pub fn on_close_requested(&self, f: impl FnMut() -> bool + 'static) -> Result<()> {
        let (cb, ud, destroy) = ffi::bool_result(f);
        check(unsafe { sys::uikit_window_on_close_requested(self.as_ptr(), cb, ud, destroy) })
    }
    /// `f()` runs after the window closed.
    pub fn on_closed(&self, f: impl FnMut() + 'static) -> Result<()> {
        let (cb, ud, destroy) = ffi::void(f);
        check(unsafe { sys::uikit_window_on_closed(self.as_ptr(), cb, ud, destroy) })
    }
    /// `f(paths)` runs when files are dropped on the window.
    pub fn on_files_dropped(&self, f: impl FnMut(Vec<String>) + 'static) -> Result<()> {
        let (cb, ud, destroy) = ffi::paths(f);
        check(unsafe { sys::uikit_window_on_files_dropped(self.as_ptr(), cb, ud, destroy) })
    }
}

impl Drop for Window {
    fn drop(&mut self) {
        unsafe { sys::uikit_window_release(self.raw.as_ptr()) }
    }
}

impl std::fmt::Debug for Window {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str("Window")
    }
}

// --- theme, jelly, i18n, settings ------------------------------------------------------------------------------------------------
/// Appearance and accent colour (applies to the whole app and is saved).
pub mod theme {
    use super::*;

    pub fn set_appearance(mode: Appearance) -> Result<()> {
        let m = match mode {
            Appearance::System => sys::UIKIT_APPEARANCE_SYSTEM,
            Appearance::Light => sys::UIKIT_APPEARANCE_LIGHT,
            Appearance::Dark => sys::UIKIT_APPEARANCE_DARK,
        };
        check(unsafe { sys::uikit_set_appearance_mode(m) })
    }
    pub fn appearance() -> Result<Appearance> {
        let mut m = 0;
        check(unsafe { sys::uikit_get_appearance_mode(&mut m) })?;
        Ok(match m {
            sys::UIKIT_APPEARANCE_LIGHT => Appearance::Light,
            sys::UIKIT_APPEARANCE_DARK => Appearance::Dark,
            _ => Appearance::System,
        })
    }
    /// The effective appearance right now.
    pub fn is_dark() -> Result<bool> {
        let mut d = false;
        check(unsafe { sys::uikit_is_dark(&mut d) })?;
        Ok(d)
    }
    pub fn set_accent(color: Color) -> Result<()> {
        check(unsafe { sys::uikit_set_accent_color(color.0) })
    }
    pub fn accent() -> Result<Color> {
        let mut c = 0;
        check(unsafe { sys::uikit_get_accent_color(&mut c) })?;
        Ok(Color(c))
    }
    pub fn set_accent_follows_system(follow: bool) -> Result<()> {
        check(unsafe { sys::uikit_set_accent_follows_system(follow) })
    }
    /// The macOS accent palette as `(name, colour)`.
    pub fn accent_choices() -> Vec<(String, Color)> {
        let n = unsafe { sys::uikit_accent_choice_count() };
        (0..n)
            .filter_map(|i| {
                let (mut name, mut c): (*const c_char, u32) = (std::ptr::null(), 0);
                if unsafe { sys::uikit_accent_choice(i, &mut name, &mut c) } != sys::UIKIT_OK {
                    return None;
                }
                Some((unsafe { string_from(name) }, Color(c)))
            })
            .collect()
    }
}

/// Elastic ("jelly") controls. The desktop's reduce-motion preference always wins.
pub mod jelly {
    use super::*;
    pub fn set_enabled(enabled: bool) -> Result<()> {
        check(unsafe { sys::uikit_jelly_set_enabled(enabled) })
    }
    pub fn enabled() -> bool {
        unsafe { sys::uikit_jelly_enabled() }
    }
    /// 0 to 1.5.
    pub fn set_intensity(intensity: f32) -> Result<()> {
        check(unsafe { sys::uikit_jelly_set_intensity(intensity) })
    }
    pub fn intensity() -> f32 {
        unsafe { sys::uikit_jelly_intensity() }
    }
    /// True when jelly is enabled and reduce-motion is off.
    pub fn active() -> bool {
        unsafe { sys::uikit_jelly_active() }
    }
}

/// Translation of the English source strings (gettext catalogues of the toolkit and of your app).
pub mod i18n {
    use super::*;
    pub fn tr(text: &str) -> String {
        let c = cstring(text);
        unsafe { string_from(sys::uikit_tr(c.as_ptr())) }
    }
    pub fn trc(context: &str, text: &str) -> String {
        let (c, t) = (cstring(context), cstring(text));
        unsafe { string_from(sys::uikit_trc(c.as_ptr(), t.as_ptr())) }
    }
    pub fn ntr(singular: &str, plural: &str, n: u64) -> String {
        let (s, p) = (cstring(singular), cstring(plural));
        unsafe { string_from(sys::uikit_ntr(s.as_ptr(), p.as_ptr(), n as std::ffi::c_ulong)) }
    }
    /// Loads your app's gettext domain.
    pub fn add_domain(domain: &str) -> Result<()> {
        let c = cstring(domain);
        check(unsafe { sys::uikit_i18n_add_domain(c.as_ptr()) })
    }
    pub fn language() -> String {
        unsafe { string_from(sys::uikit_i18n_language()) }
    }
}

/// The app's persistent key/value store (`~/.config/uikit/<name>/`).
pub mod settings {
    use super::*;
    pub fn get_string(key: &str, fallback: &str) -> Result<String> {
        let (k, f) = (cstring(key), cstring(fallback));
        let mut p: *const c_char = std::ptr::null();
        check(unsafe { sys::uikit_settings_get_string(k.as_ptr(), f.as_ptr(), &mut p) })?;
        Ok(unsafe { string_from(p) })
    }
    pub fn get_i32(key: &str, fallback: i32) -> Result<i32> {
        let k = cstring(key);
        let mut v = 0;
        check(unsafe { sys::uikit_settings_get_int(k.as_ptr(), fallback, &mut v) })?;
        Ok(v)
    }
    pub fn get_f64(key: &str, fallback: f64) -> Result<f64> {
        let k = cstring(key);
        let mut v = 0.0;
        check(unsafe { sys::uikit_settings_get_double(k.as_ptr(), fallback, &mut v) })?;
        Ok(v)
    }
    pub fn get_bool(key: &str, fallback: bool) -> Result<bool> {
        let k = cstring(key);
        let mut v = false;
        check(unsafe { sys::uikit_settings_get_bool(k.as_ptr(), fallback, &mut v) })?;
        Ok(v)
    }
    pub fn set_string(key: &str, value: &str) -> Result<()> {
        let (k, v) = (cstring(key), cstring(value));
        check(unsafe { sys::uikit_settings_set_string(k.as_ptr(), v.as_ptr()) })
    }
    pub fn set_i32(key: &str, value: i32) -> Result<()> {
        let k = cstring(key);
        check(unsafe { sys::uikit_settings_set_int(k.as_ptr(), value) })
    }
    pub fn set_f64(key: &str, value: f64) -> Result<()> {
        let k = cstring(key);
        check(unsafe { sys::uikit_settings_set_double(k.as_ptr(), value) })
    }
    pub fn set_bool(key: &str, value: bool) -> Result<()> {
        let k = cstring(key);
        check(unsafe { sys::uikit_settings_set_bool(k.as_ptr(), value) })
    }
    pub fn remove(key: &str) -> Result<()> {
        let k = cstring(key);
        check(unsafe { sys::uikit_settings_remove(k.as_ptr()) })
    }
    pub fn contains(key: &str) -> Result<bool> {
        let k = cstring(key);
        let mut v = false;
        check(unsafe { sys::uikit_settings_contains(k.as_ptr(), &mut v) })?;
        Ok(v)
    }
}
