//! Callback trampolines: Rust closures as `(fn, user_data, destroy)` triples with correct ownership.
//!
//! A closure is boxed; the box is leaked into `user_data` and reclaimed by `destroy`, which libuikit_c calls exactly
//! once (when the callback is replaced or its owner dies, or immediately if the call that took it failed).
//! Panics are caught at the boundary (unwinding into C is undefined behaviour) and reported on stderr.

use std::ffi::{c_char, c_void, CStr, CString};
use std::panic::{catch_unwind, AssertUnwindSafe};

use pulsar_uikit_sys as sys;

pub(crate) type Triple<F> = (F, *mut c_void, sys::UikitDestroyFn);

pub(crate) fn cstring(s: &str) -> CString {
    // A C string cannot hold NUL: drop them instead of failing a UI call over it.
    CString::new(s).unwrap_or_else(|_| CString::new(s.replace('\0', "")).expect("NULs removed"))
}

/// # Safety
/// `p` must be NULL or a valid NUL-terminated string.
pub(crate) unsafe fn string_from(p: *const c_char) -> String {
    if p.is_null() { String::new() } else { CStr::from_ptr(p).to_string_lossy().into_owned() }
}

fn guard<R: Default>(f: impl FnOnce() -> R) -> R {
    match catch_unwind(AssertUnwindSafe(f)) {
        Ok(r) => r,
        Err(payload) => {
            let msg = payload
                .downcast_ref::<&str>()
                .map(|s| s.to_string())
                .or_else(|| payload.downcast_ref::<String>().cloned())
                .unwrap_or_else(|| "non-string panic".into());
            eprintln!("pulsar-uikit: a callback panicked: {msg}");
            R::default()
        }
    }
}

unsafe extern "C" fn drop_box<F>(ud: *mut c_void) {
    drop(Box::from_raw(ud as *mut F));
}

pub(crate) fn void<F: FnMut() + 'static>(f: F) -> Triple<sys::UikitVoidFn> {
    unsafe extern "C" fn call<F: FnMut()>(ud: *mut c_void) {
        let f = &mut *(ud as *mut F);
        guard(|| f());
    }
    (Some(call::<F>), Box::into_raw(Box::new(f)) as *mut c_void, Some(drop_box::<F>))
}

pub(crate) fn boolean<F: FnMut(bool) + 'static>(f: F) -> Triple<sys::UikitBoolFn> {
    unsafe extern "C" fn call<F: FnMut(bool)>(v: bool, ud: *mut c_void) {
        let f = &mut *(ud as *mut F);
        guard(|| f(v));
    }
    (Some(call::<F>), Box::into_raw(Box::new(f)) as *mut c_void, Some(drop_box::<F>))
}

pub(crate) fn integer<F: FnMut(i32) + 'static>(f: F) -> Triple<sys::UikitIntFn> {
    unsafe extern "C" fn call<F: FnMut(i32)>(v: i32, ud: *mut c_void) {
        let f = &mut *(ud as *mut F);
        guard(|| f(v));
    }
    (Some(call::<F>), Box::into_raw(Box::new(f)) as *mut c_void, Some(drop_box::<F>))
}

pub(crate) fn real<F: FnMut(f64) + 'static>(f: F) -> Triple<sys::UikitDoubleFn> {
    unsafe extern "C" fn call<F: FnMut(f64)>(v: f64, ud: *mut c_void) {
        let f = &mut *(ud as *mut F);
        guard(|| f(v));
    }
    (Some(call::<F>), Box::into_raw(Box::new(f)) as *mut c_void, Some(drop_box::<F>))
}

pub(crate) fn string<F: FnMut(&str) + 'static>(f: F) -> Triple<sys::UikitStringFn> {
    unsafe extern "C" fn call<F: FnMut(&str)>(v: *const c_char, ud: *mut c_void) {
        let f = &mut *(ud as *mut F);
        let s = string_from(v);
        guard(|| f(&s));
    }
    (Some(call::<F>), Box::into_raw(Box::new(f)) as *mut c_void, Some(drop_box::<F>))
}

pub(crate) fn bool_result<F: FnMut() -> bool + 'static>(f: F) -> Triple<sys::UikitBoolResultFn> {
    unsafe extern "C" fn call<F: FnMut() -> bool>(ud: *mut c_void) -> bool {
        let f = &mut *(ud as *mut F);
        match catch_unwind(AssertUnwindSafe(|| f())) {
            Ok(v) => v,
            Err(_) => {
                eprintln!("pulsar-uikit: a close-request callback panicked; allowing the close");
                true
            }
        }
    }
    (Some(call::<F>), Box::into_raw(Box::new(f)) as *mut c_void, Some(drop_box::<F>))
}

pub(crate) fn paths<F: FnMut(Vec<String>) + 'static>(f: F) -> Triple<sys::UikitPathsFn> {
    unsafe extern "C" fn call<F: FnMut(Vec<String>)>(p: *const *const c_char, n: usize, ud: *mut c_void) {
        let f = &mut *(ud as *mut F);
        let v = (0..n).map(|i| string_from(*p.add(i))).collect();
        guard(|| f(v));
    }
    (Some(call::<F>), Box::into_raw(Box::new(f)) as *mut c_void, Some(drop_box::<F>))
}

/// For `Send` closures that may run on a thread other than the one that created them (`post`).
pub(crate) fn void_send<F: FnOnce() + Send + 'static>(f: F) -> Triple<sys::UikitVoidFn> {
    let mut slot = Some(f);
    void(move || {
        if let Some(f) = slot.take() {
            f();
        }
    })
}

/// For state observers: the callback gets the (borrowed) state pointer, valid during the call.
pub(crate) fn state<F: FnMut(*mut sys::UikitState) + 'static>(f: F) -> Triple<sys::UikitStateFn> {
    unsafe extern "C" fn call<F: FnMut(*mut sys::UikitState)>(s: *mut sys::UikitState, ud: *mut c_void) {
        let f = &mut *(ud as *mut F);
        guard(|| f(s));
    }
    (Some(call::<F>), Box::into_raw(Box::new(f)) as *mut c_void, Some(drop_box::<F>))
}
