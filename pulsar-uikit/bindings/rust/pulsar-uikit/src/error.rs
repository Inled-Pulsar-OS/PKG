//! Errors: every failing call of the C API becomes an [`Error`] with the library's message.

use pulsar_uikit_sys as sys;
use std::ffi::CStr;
use std::fmt;

/// What went wrong, as reported by libuikit_c.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
#[non_exhaustive]
pub enum ErrorKind {
    /// An argument was rejected (index out of range, ...).
    InvalidArgument,
    /// A call was made off the UI thread.
    WrongThread,
    /// No [`App`](crate::App) exists (or it was dropped).
    NoApp,
    /// An [`App`](crate::App) already exists in this process.
    AppExists,
    /// No display to open windows on (`DISPLAY` / `WAYLAND_DISPLAY` unset).
    NoDisplay,
    /// The widget is not of the kind the call needs.
    TypeMismatch,
    /// The window or widget is no longer valid.
    Closed,
    /// Something looked up does not exist.
    NotFound,
    /// The loaded library does not match the C ABI this crate was built for.
    AbiMismatch,
    /// The operation itself failed (an image could not be decoded, ...).
    Failed,
    /// Anything else (including statuses newer than this crate).
    Other,
}

/// A failed call into libuikit_c.
#[derive(Clone, Debug)]
pub struct Error {
    kind: ErrorKind,
    status: i32,
    message: String,
}

/// `Result` with this crate's [`Error`].
pub type Result<T> = std::result::Result<T, Error>;

impl Error {
    pub(crate) fn new(kind: ErrorKind, message: impl Into<String>) -> Error {
        Error { kind, status: 0, message: message.into() }
    }

    /// Builds the error for a non-zero status using `uikit_last_error()`.
    pub(crate) fn from_status(status: i32) -> Error {
        // SAFETY: uikit_last_error returns a valid NUL-terminated string (possibly empty), valid until the next failing call.
        let message = unsafe {
            let p = sys::uikit_last_error();
            if p.is_null() { String::new() } else { CStr::from_ptr(p).to_string_lossy().into_owned() }
        };
        let kind = match status {
            sys::UIKIT_ERR_INVALID_ARGUMENT => ErrorKind::InvalidArgument,
            sys::UIKIT_ERR_WRONG_THREAD => ErrorKind::WrongThread,
            sys::UIKIT_ERR_NO_APP => ErrorKind::NoApp,
            sys::UIKIT_ERR_APP_EXISTS => ErrorKind::AppExists,
            sys::UIKIT_ERR_NO_DISPLAY => ErrorKind::NoDisplay,
            sys::UIKIT_ERR_TYPE_MISMATCH => ErrorKind::TypeMismatch,
            sys::UIKIT_ERR_CLOSED => ErrorKind::Closed,
            sys::UIKIT_ERR_NOT_FOUND => ErrorKind::NotFound,
            sys::UIKIT_ERR_ABI_MISMATCH => ErrorKind::AbiMismatch,
            sys::UIKIT_ERR_FAILED => ErrorKind::Failed,
            _ => ErrorKind::Other,
        };
        Error { kind, status, message }
    }

    /// The failure category.
    pub fn kind(&self) -> ErrorKind {
        self.kind
    }

    /// The raw `UikitStatus` code (0 for errors raised by the Rust layer itself).
    pub fn status(&self) -> i32 {
        self.status
    }

    /// The library's description of the failure.
    pub fn message(&self) -> &str {
        &self.message
    }
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        if self.message.is_empty() {
            write!(f, "uikit error {:?}", self.kind)
        } else {
            write!(f, "uikit: {} ({:?})", self.message, self.kind)
        }
    }
}

impl std::error::Error for Error {}

/// Turns a `UikitStatus` into a `Result`.
pub(crate) fn check(status: sys::UikitStatus) -> Result<()> {
    if status == sys::UIKIT_OK {
        Ok(())
    } else {
        Err(Error::from_status(status))
    }
}

/// A pointer returned by a `*_new` function, or the error the library reported.
pub(crate) fn created<T>(ptr: *mut T) -> Result<std::ptr::NonNull<T>> {
    std::ptr::NonNull::new(ptr).ok_or_else(|| {
        // SAFETY: plain getter.
        Error::from_status(unsafe { sys::uikit_last_status() })
    })
}
