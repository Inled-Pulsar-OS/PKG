//! Menus, menu buttons and popovers.

use std::marker::PhantomData;
use std::ptr::NonNull;

use pulsar_uikit_sys as sys;

use crate::error::{check, created, Error, Result};
use crate::ffi::{self, cstring};
use crate::widget::{widget_type, PopupEdge, Widget};
use crate::Icon;
use std::ops::Deref;

/// A list of actions for a [`MenuButton`]. Items are added in order; a menu can be shared by several buttons.
pub struct Menu {
    raw: NonNull<sys::UikitMenu>,
    _ui_thread: PhantomData<*const ()>,
}

/// Handle to an item of a [`Menu`], to change it after creation.
#[derive(Clone, Copy, Debug)]
pub struct ItemId(i32);

impl Menu {
    pub fn new() -> Result<Menu> {
        Ok(Menu { raw: created(unsafe { sys::uikit_menu_new() })?, _ui_thread: PhantomData })
    }

    fn index(i: i32) -> Result<ItemId> {
        if i < 0 {
            Err(Error::from_status(unsafe { sys::uikit_last_status() }))
        } else {
            Ok(ItemId(i))
        }
    }

    /// Adds an action. `action` runs on the UI thread when the item is chosen.
    pub fn item(&self, title: &str, action: impl FnMut() + 'static) -> Result<ItemId> {
        self.item_with_icon(title, Icon::None, action)
    }
    pub fn item_with_icon(&self, title: &str, icon: Icon, action: impl FnMut() + 'static) -> Result<ItemId> {
        let t = cstring(title);
        let (cb, ud, destroy) = ffi::void(action);
        Menu::index(unsafe { sys::uikit_menu_add_item(self.raw.as_ptr(), t.as_ptr(), icon as u16, cb, ud, destroy) })
    }
    pub fn separator(&self) -> Result<ItemId> {
        Menu::index(unsafe { sys::uikit_menu_add_separator(self.raw.as_ptr()) })
    }
    pub fn submenu(&self, title: &str, submenu: &Menu) -> Result<ItemId> {
        let t = cstring(title);
        Menu::index(unsafe { sys::uikit_menu_add_submenu(self.raw.as_ptr(), t.as_ptr(), 0, submenu.raw.as_ptr()) })
    }
    pub fn set_enabled(&self, item: ItemId, enabled: bool) -> Result<()> {
        check(unsafe { sys::uikit_menu_item_set_enabled(self.raw.as_ptr(), item.0, enabled) })
    }
    pub fn set_checked(&self, item: ItemId, checked: bool) -> Result<()> {
        check(unsafe { sys::uikit_menu_item_set_checked(self.raw.as_ptr(), item.0, checked) })
    }
    pub fn set_destructive(&self, item: ItemId, destructive: bool) -> Result<()> {
        check(unsafe { sys::uikit_menu_item_set_destructive(self.raw.as_ptr(), item.0, destructive) })
    }
    /// Shortcut text shown next to the item, for example `"Ctrl+C"` (display only).
    pub fn set_shortcut(&self, item: ItemId, text: &str) -> Result<()> {
        let c = cstring(text);
        check(unsafe { sys::uikit_menu_item_set_shortcut(self.raw.as_ptr(), item.0, c.as_ptr()) })
    }
}

impl Drop for Menu {
    fn drop(&mut self) {
        unsafe { sys::uikit_menu_release(self.raw.as_ptr()) }
    }
}

widget_type!(
    /// A button that opens a [`Menu`].
    MenuButton
);
impl MenuButton {
    pub fn new(title: &str, menu: &Menu) -> Result<MenuButton> {
        let t = cstring(title);
        Ok(MenuButton(Widget::from_raw(unsafe { sys::uikit_menu_button_new(t.as_ptr(), menu.raw.as_ptr()) })?))
    }
    pub fn icon(self, icon: Icon) -> Self {
        unsafe { sys::uikit_menu_button_set_icon(self.0.as_ptr(), icon as u16) };
        self
    }
    pub fn borderless(self) -> Self {
        unsafe { sys::uikit_menu_button_set_borderless(self.0.as_ptr(), true) };
        self
    }
    pub fn set_menu(&self, menu: &Menu) -> Result<()> {
        check(unsafe { sys::uikit_menu_button_set_menu(self.0.as_ptr(), menu.raw.as_ptr()) })
    }
}

widget_type!(
    /// Floating content anchored to another widget.
    Popover
);
impl Popover {
    pub fn new(content: impl AsRef<Widget>) -> Result<Popover> {
        Ok(Popover(Widget::from_raw(unsafe { sys::uikit_popover_new(content.as_ref().as_ptr()) })?))
    }
    pub fn show(&self, anchor: impl AsRef<Widget>, edge: PopupEdge) -> Result<()> {
        check(unsafe { sys::uikit_popover_show(self.0.as_ptr(), anchor.as_ref().as_ptr(), edge.raw()) })
    }
    pub fn dismiss(&self) -> Result<()> {
        check(unsafe { sys::uikit_popover_dismiss(self.0.as_ptr()) })
    }
    pub fn is_shown(&self) -> Result<bool> {
        let mut v = false;
        check(unsafe { sys::uikit_popover_is_shown(self.0.as_ptr(), &mut v) })?;
        Ok(v)
    }
    pub fn on_dismiss(self, f: impl FnMut() + 'static) -> Self {
        let (cb, ud, destroy) = ffi::void(f);
        unsafe { sys::uikit_popover_on_dismiss(self.0.as_ptr(), cb, ud, destroy) };
        self
    }
}
