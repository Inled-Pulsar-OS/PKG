//! gettext glue. Strings are marked with `tr("English text")`; `pulsar-i18n` extracts
//! them into `po/pulsaros-recovery.pot` and the package build compiles the catalogues.
use std::ffi::CString;
use std::os::raw::c_char;

const DOMAIN: &str = "pulsaros-recovery";

extern "C" {
    fn bindtextdomain(domain: *const c_char, dir: *const c_char) -> *mut c_char;
    fn bind_textdomain_codeset(domain: *const c_char, codeset: *const c_char) -> *mut c_char;
}

/// Binds the catalogue. `PULSAR_LOCALEDIR` lets tests point at an uninstalled one.
pub(crate) fn init() {
    let dir = std::env::var("PULSAR_LOCALEDIR").unwrap_or_else(|_| "/usr/share/locale".to_string());
    if let (Ok(d), Ok(p), Ok(c)) = (CString::new(DOMAIN), CString::new(dir), CString::new("UTF-8")) {
        // SAFETY: plain libc calls with valid NUL-terminated strings that outlive the calls.
        unsafe {
            bindtextdomain(d.as_ptr(), p.as_ptr());
            bind_textdomain_codeset(d.as_ptr(), c.as_ptr());
        }
    }
}

pub(crate) fn tr(msgid: &str) -> String {
    glib::dgettext(Some(DOMAIN), msgid).to_string()
}

/// Fills `{name}` placeholders of an (already translated) template.
pub(crate) fn fill(template: String, args: &[(&str, &str)]) -> String {
    args.iter().fold(template, |t, (k, v)| t.replace(&format!("{{{}}}", k), v))
}
