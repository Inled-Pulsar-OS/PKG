//! Observable values that can be bound to widgets.

use std::marker::PhantomData;
use std::ptr::NonNull;

use pulsar_uikit_sys as sys;

use crate::error::{check, created, Result};
use crate::ffi::{cstring, string_from};

mod sealed {
    pub trait Sealed {}
}

/// A type a [`State`] can hold: `bool`, `i32`, `f64` or `String`.
pub trait StateValue: sealed::Sealed + Sized {
    #[doc(hidden)]
    fn create(value: &Self) -> *mut sys::UikitState;
    #[doc(hidden)]
    fn set(state: *mut sys::UikitState, value: &Self) -> sys::UikitStatus;
    #[doc(hidden)]
    fn get(state: *mut sys::UikitState) -> Result<Self>;
}

/// Marks the widgets a `State<T>` can be bound to: [`WidgetExt::bind`](crate::WidgetExt::bind) only compiles when the
/// widget's value type is `T` (a `Label` binds to a `State<String>`, a `Slider` to a `State<f64>`...).
pub trait Bindable<T> {}

macro_rules! state_value {
    ($t:ty, $new:ident, $set:ident, $get:ident, |$v:ident| $conv:expr, $init:expr) => {
        impl sealed::Sealed for $t {}
        impl StateValue for $t {
            fn create($v: &Self) -> *mut sys::UikitState {
                unsafe { sys::$new($conv) }
            }
            fn set(state: *mut sys::UikitState, $v: &Self) -> sys::UikitStatus {
                unsafe { sys::$set(state, $conv) }
            }
            fn get(state: *mut sys::UikitState) -> Result<Self> {
                let mut out = $init;
                check(unsafe { sys::$get(state, &mut out) })?;
                Ok(out)
            }
        }
    };
}
state_value!(bool, uikit_state_new_bool, uikit_state_set_bool, uikit_state_get_bool, |v| *v, false);
state_value!(i32, uikit_state_new_int, uikit_state_set_int, uikit_state_get_int, |v| *v, 0i32);
state_value!(f64, uikit_state_new_double, uikit_state_set_double, uikit_state_get_double, |v| *v, 0.0f64);

impl sealed::Sealed for String {}
impl StateValue for String {
    fn create(value: &Self) -> *mut sys::UikitState {
        let c = cstring(value);
        unsafe { sys::uikit_state_new_string(c.as_ptr()) }
    }
    fn set(state: *mut sys::UikitState, value: &Self) -> sys::UikitStatus {
        let c = cstring(value);
        unsafe { sys::uikit_state_set_string(state, c.as_ptr()) }
    }
    fn get(state: *mut sys::UikitState) -> Result<Self> {
        let mut p: *const std::ffi::c_char = std::ptr::null();
        check(unsafe { sys::uikit_state_get_string(state, &mut p) })?;
        Ok(unsafe { string_from(p) })
    }
}

/// An observable value. Setting it updates every bound widget and runs the observers; a bound control that the user
/// changes writes back into it. Cloning a `State` gives another handle to the same value.
///
/// `!Send`: like every UI object it belongs to the UI thread.
pub struct State<T: StateValue> {
    raw: NonNull<sys::UikitState>,
    _marker: PhantomData<(*const (), T)>,
}

/// Returned by [`State::observe`]; pass it to [`State::unobserve`] to stop the notifications.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Observer(u64);

impl<T: StateValue> State<T> {
    pub fn new(value: T) -> Result<State<T>> {
        Ok(State { raw: created(T::create(&value))?, _marker: PhantomData })
    }
    pub(crate) fn as_ptr(&self) -> *mut sys::UikitState {
        self.raw.as_ptr()
    }
    pub fn get(&self) -> Result<T> {
        T::get(self.as_ptr())
    }
    pub fn set(&self, value: T) -> Result<()> {
        check(T::set(self.as_ptr(), &value))
    }
    /// Calls `f(&new_value)` whenever the value changes (by code or by a bound control). The closure lives as long as
    /// the state (or until `unobserve`).
    pub fn observe(&self, mut f: impl FnMut(&T) + 'static) -> Result<Observer> {
        let (cb, ud, destroy) = crate::ffi::state(move |state| {
            if let Ok(v) = T::get(state) {
                f(&v);
            }
        });
        let mut id = 0u64;
        check(unsafe { sys::uikit_state_observe(self.as_ptr(), cb, ud, destroy, &mut id) })?;
        Ok(Observer(id))
    }
    pub fn unobserve(&self, observer: Observer) -> Result<()> {
        check(unsafe { sys::uikit_state_unobserve(self.as_ptr(), observer.0) })
    }
}

impl<T: StateValue> Clone for State<T> {
    fn clone(&self) -> Self {
        // SAFETY: live handle; retain returns a new handle to the same value.
        let raw = unsafe { sys::uikit_state_retain(self.as_ptr()) };
        State { raw: NonNull::new(raw).expect("uikit_state_retain failed"), _marker: PhantomData }
    }
}

impl<T: StateValue> Drop for State<T> {
    fn drop(&mut self) {
        unsafe { sys::uikit_state_release(self.raw.as_ptr()) }
    }
}

impl<T: StateValue + std::fmt::Debug> std::fmt::Debug for State<T> {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self.get() {
            Ok(v) => write!(f, "State({v:?})"),
            Err(_) => write!(f, "State(<unavailable>)"),
        }
    }
}
