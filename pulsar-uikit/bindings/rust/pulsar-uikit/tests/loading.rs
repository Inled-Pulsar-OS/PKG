//! Checks that need no display: ABI, versions, translation without an App, and the clean NoDisplay error.
use pulsar_uikit::*;

#[test]
fn library_and_abi() {
    assert!(abi_compatible());
    assert_eq!(abi_version().0, pulsar_uikit_sys::ABI.0);
    assert!(library_version().split('.').count() == 3);
}

#[test]
fn colours() {
    assert_eq!(Color::from_hex("#0A84FF"), Some(Color(0x0A84FFFF)));
    assert_eq!(Color::from_hex("0A84FF80"), Some(Color(0x0A84FF80)));
    assert_eq!(Color::from_hex("#fff"), Some(Color(0xFFFFFFFF)));
    assert_eq!(Color::rgb(10, 132, 255), Color(0x0A84FFFF));
    assert_eq!(Color(0x0A84FFFF).to_hex(), "#0A84FF");
    assert_eq!(Color::from_hex("#12"), None);
}

#[test]
fn translation_needs_no_app() {
    assert!(!i18n::tr("Hello").is_empty());
}

#[test]
fn icons_match_the_library() {
    assert!(Icon::Gear as u16 > 0);
    assert!(unsafe { pulsar_uikit_sys::uikit_icon_count() } > Icon::Gear as u32);
}

#[test]
fn calls_without_an_app_fail_cleanly() {
    let e = Label::new("x").err().expect("no App: creating a widget must fail");
    assert_eq!(e.kind(), ErrorKind::NoApp);
    assert!(!e.message().is_empty());
}

// Keep this test last in the file's reading order but independent: it only edits the environment of this process.
#[test]
fn no_display_is_a_clean_error() {
    for var in ["DISPLAY", "WAYLAND_DISPLAY", "SDL_VIDEO_DRIVER"] {
        std::env::remove_var(var);
    }
    let e = App::new("rust-no-display", None).err().expect("no display: App::new must fail");
    assert_eq!(e.kind(), ErrorKind::NoDisplay);
    assert!(e.to_string().contains("display"), "{e}");
}
