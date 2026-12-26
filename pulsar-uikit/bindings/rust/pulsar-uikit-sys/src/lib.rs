//! Raw, `unsafe` FFI bindings to `libuikit_c`, the stable C API of pulsar-uikit (`<uikit/uikit_c.h>`).
//!
//! Most programs want the safe [`pulsar-uikit`](https://docs.rs/pulsar-uikit) crate instead. Read the header's
//! contract (ownership, threads, callbacks) before calling anything here.
//!
//! `bindings.rs` is generated from the header (`tools/gen_c_bindings.py`) and `icons.rs` from `icon.hpp`
//! (`tools/gen_c_icons.py`); do not edit them by hand.

mod bindings;
pub mod icons;

pub use bindings::*;
pub use icons::Icon;

/// The C ABI version this crate was generated against, as `(major, minor)`.
pub const ABI: (u32, u32) = (UIKIT_C_ABI_VERSION_MAJOR, UIKIT_C_ABI_VERSION_MINOR);

/// True when the loaded library can serve this crate: same major, library minor at least ours.
pub fn abi_compatible() -> bool {
    // SAFETY: pure function of the library; needs no app.
    unsafe { uikit_c_abi_compatible(UIKIT_C_ABI_VERSION) }
}
