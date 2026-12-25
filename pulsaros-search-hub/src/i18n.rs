//! Tiny gettext runtime (std only): reads `.mo` catalogues with msgctxt and plural forms.
//!
//! * `tr("Open")`                      -> translated text, or the English `msgid` when missing.
//! * `trc("menu", "Open")`             -> same, with a context (`pgettext`).
//! * `ntr("{n} file", "{n} files", n)` -> plural form for `n`.
//! * `tr_noop("Text")`                 -> marks a static string for extraction, returns it unchanged
//!   (translate later with `tr(text)`).
//! * `fill(tr("Hello {name}"), &[("name", x)])` replaces named placeholders.
//!
//! The language comes from `LANGUAGE`, `LC_ALL`, `LC_MESSAGES`, `LANG` (in that order of precedence, like
//! gettext). Catalogues are searched in `$PULSAR_LOCALEDIR`, `/usr/share/locale` and `$XDG_DATA_DIRS/locale`.
//! Unit tests of the rest of the crate always see English (the lookup is disabled with `cfg(test)`).
use std::path::PathBuf;
#[cfg(not(test))]
use std::sync::OnceLock;

pub const DOMAIN: &str = "pulsaros-search-hub";

// --- Plural-Forms expression ("n != 1", "n%10==1 && n%100!=11 ? 0 : ...") ----------------------------------
struct Plural<'a> {
    s: &'a [u8],
    i: usize,
    n: i64,
}

impl<'a> Plural<'a> {
    fn eval(expr: &str, n: u64) -> i64 {
        let mut p = Plural { s: expr.as_bytes(), i: 0, n: n as i64 };
        p.ternary().max(0)
    }
    fn ws(&mut self) {
        while self.i < self.s.len() && (self.s[self.i] == b' ' || self.s[self.i] == b'\t') {
            self.i += 1;
        }
    }
    fn eat(&mut self, tok: &str) -> bool {
        self.ws();
        if self.s[self.i..].starts_with(tok.as_bytes()) {
            self.i += tok.len();
            true
        } else {
            false
        }
    }
    fn ternary(&mut self) -> i64 {
        let c = self.or();
        if self.eat("?") {
            let a = self.ternary();
            self.eat(":");
            let b = self.ternary();
            return if c != 0 { a } else { b };
        }
        c
    }
    fn or(&mut self) -> i64 {
        let mut v = self.and();
        while self.eat("||") {
            let r = self.and();
            v = (v != 0 || r != 0) as i64;
        }
        v
    }
    fn and(&mut self) -> i64 {
        let mut v = self.eq();
        while self.eat("&&") {
            let r = self.eq();
            v = (v != 0 && r != 0) as i64;
        }
        v
    }
    fn eq(&mut self) -> i64 {
        let mut v = self.rel();
        loop {
            if self.eat("==") {
                v = (v == self.rel()) as i64;
            } else if self.eat("!=") {
                v = (v != self.rel()) as i64;
            } else {
                return v;
            }
        }
    }
    fn rel(&mut self) -> i64 {
        let mut v = self.add();
        loop {
            if self.eat("<=") {
                v = (v <= self.add()) as i64;
            } else if self.eat(">=") {
                v = (v >= self.add()) as i64;
            } else if self.eat("<") {
                v = (v < self.add()) as i64;
            } else if self.eat(">") {
                v = (v > self.add()) as i64;
            } else {
                return v;
            }
        }
    }
    fn add(&mut self) -> i64 {
        let mut v = self.mul();
        loop {
            if self.eat("+") {
                v += self.mul();
            } else if self.eat("-") {
                v -= self.mul();
            } else {
                return v;
            }
        }
    }
    fn mul(&mut self) -> i64 {
        let mut v = self.unary();
        loop {
            if self.eat("*") {
                v *= self.unary();
            } else if self.eat("%") {
                let d = self.unary();
                v = if d != 0 { v % d } else { 0 };
            } else if self.eat("/") {
                let d = self.unary();
                v = if d != 0 { v / d } else { 0 };
            } else {
                return v;
            }
        }
    }
    fn unary(&mut self) -> i64 {
        if self.eat("!") {
            return (self.unary() == 0) as i64;
        }
        self.ws();
        if self.eat("(") {
            let v = self.ternary();
            self.eat(")");
            return v;
        }
        if self.i < self.s.len() && self.s[self.i] == b'n' {
            self.i += 1;
            return self.n;
        }
        let mut v = 0i64;
        while self.i < self.s.len() && self.s[self.i].is_ascii_digit() {
            v = v * 10 + (self.s[self.i] - b'0') as i64;
            self.i += 1;
        }
        v
    }
}

// --- One loaded .mo file ----------------------------------------------------------------------------------------
pub struct Catalog {
    data: Vec<u8>,
    big: bool,
    count: usize,
    orig: usize,
    trans: usize,
    plural: String,
}

impl Catalog {
    pub fn parse(data: Vec<u8>) -> Option<Catalog> {
        if data.len() < 28 {
            return None;
        }
        let magic = u32::from_le_bytes(data[0..4].try_into().ok()?);
        let big = match magic {
            0x9504_12de => false,
            0xde12_0495 => true,
            _ => return None,
        };
        let mut c = Catalog { data, big, count: 0, orig: 0, trans: 0, plural: "n != 1".into() };
        c.count = c.u32(8) as usize;
        c.orig = c.u32(12) as usize;
        c.trans = c.u32(16) as usize;
        if c.orig.checked_add(8 * c.count)? > c.data.len() || c.trans.checked_add(8 * c.count)? > c.data.len() {
            return None;
        }
        if let Some(h) = c.find(b"", 0) {
            let h = String::from_utf8_lossy(h).into_owned();
            if let Some(p) = h.find("plural=") {
                let rest = &h[p + 7..];
                let end = rest.find('\n').unwrap_or(rest.len());
                c.plural = rest[..end].trim().trim_end_matches(';').trim().to_string();
            }
        }
        Some(c)
    }

    fn u32(&self, off: usize) -> u32 {
        match self.data.get(off..off + 4) {
            Some(b) => {
                let a = [b[0], b[1], b[2], b[3]];
                if self.big { u32::from_be_bytes(a) } else { u32::from_le_bytes(a) }
            }
            None => 0,
        }
    }

    fn slice(&self, table: usize, i: usize) -> Option<&[u8]> {
        let len = self.u32(table + 8 * i) as usize;
        let off = self.u32(table + 8 * i + 4) as usize;
        self.data.get(off..off.checked_add(len)?)
    }

    /// Translation of `key` (`ctx\x04msgid`, or `singular\0plural` for plurals); `form` picks the plural form.
    pub fn find(&self, key: &[u8], form: usize) -> Option<&[u8]> {
        let (mut lo, mut hi) = (0usize, self.count);
        while lo < hi {
            let mid = (lo + hi) / 2;
            let id = self.slice(self.orig, mid)?;
            match id.cmp(key) {
                std::cmp::Ordering::Equal => {
                    let t = self.slice(self.trans, mid)?;
                    let part = t.split(|&b| b == 0).nth(form).or_else(|| t.split(|&b| b == 0).next())?;
                    return if part.is_empty() { None } else { Some(part) };
                }
                std::cmp::Ordering::Less => lo = mid + 1,
                std::cmp::Ordering::Greater => hi = mid,
            }
        }
        None
    }

    pub fn gettext(&self, key: &str) -> Option<String> {
        self.find(key.as_bytes(), 0).map(|b| String::from_utf8_lossy(b).into_owned())
    }

    pub fn ngettext(&self, singular: &str, plural: &str, n: u64) -> Option<String> {
        let key = format!("{singular}\0{plural}");
        let form = Plural::eval(&self.plural, n) as usize;
        self.find(key.as_bytes(), form).map(|b| String::from_utf8_lossy(b).into_owned())
    }
}

// --- Language detection and catalogue search ----------------------------------------------------------------------
/// Language tags in order of preference, from the environment values (`LANGUAGE` first, like gettext).
pub fn candidates(language: Option<&str>, lc_all: Option<&str>, lc_messages: Option<&str>, lang: Option<&str>) -> Vec<String> {
    let mut out: Vec<String> = Vec::new();
    let mut add = |entry: &str| {
        let tag: String = entry.split(['.', '@']).next().unwrap_or("").replace('-', "_");
        if tag.is_empty() || tag == "C" || tag == "POSIX" {
            return;
        }
        if !out.contains(&tag) {
            out.push(tag.clone());
        }
        if let Some((base, _)) = tag.split_once('_') {
            if !out.iter().any(|t| t == base) {
                out.push(base.to_string());
            }
        }
    };
    if let Some(l) = language.filter(|l| !l.is_empty()) {
        l.split(':').for_each(&mut add);
    }
    if let Some(v) = [lc_all, lc_messages, lang].into_iter().flatten().find(|v| !v.is_empty()) {
        v.split(':').for_each(&mut add);
    }
    out
}

#[cfg_attr(test, allow(dead_code))]
fn locale_dirs() -> Vec<PathBuf> {
    let mut dirs = Vec::new();
    if let Some(d) = std::env::var_os("PULSAR_LOCALEDIR").filter(|d| !d.is_empty()) {
        dirs.push(PathBuf::from(d));
    }
    dirs.push(PathBuf::from("/usr/share/locale"));
    if let Ok(xdg) = std::env::var("XDG_DATA_DIRS") {
        for d in xdg.split(':').filter(|d| !d.is_empty()) {
            dirs.push(PathBuf::from(d).join("locale"));
        }
    }
    dirs
}

/// First catalogue of `domain` for the first language that has one.
pub fn load_domain(domain: &str, langs: &[String], dirs: &[PathBuf]) -> Option<Catalog> {
    for lang in langs {
        for dir in dirs {
            let path = dir.join(lang).join("LC_MESSAGES").join(format!("{domain}.mo"));
            if let Some(c) = std::fs::read(&path).ok().and_then(Catalog::parse) {
                return Some(c);
            }
        }
    }
    None
}

#[cfg(not(test))]
fn catalog() -> Option<&'static Catalog> {
    static CAT: OnceLock<Option<Catalog>> = OnceLock::new();
    CAT.get_or_init(|| {
        let env = |k: &str| std::env::var(k).ok();
        let langs = candidates(env("LANGUAGE").as_deref(), env("LC_ALL").as_deref(), env("LC_MESSAGES").as_deref(), env("LANG").as_deref());
        load_domain(DOMAIN, &langs, &locale_dirs())
    })
    .as_ref()
}

#[cfg(test)]
fn catalog() -> Option<&'static Catalog> {
    None
}

/// Translated text for `msgid` (English when there is no translation).
pub fn tr(msgid: &str) -> String {
    catalog().and_then(|c| c.gettext(msgid)).unwrap_or_else(|| msgid.to_string())
}

/// Same with a context, for words that translate differently depending on use.
pub fn trc(ctx: &str, msgid: &str) -> String {
    catalog().and_then(|c| c.gettext(&format!("{ctx}\u{4}{msgid}"))).unwrap_or_else(|| msgid.to_string())
}

/// Plural: `ntr("{n} file", "{n} files", n)`.
pub fn ntr(singular: &str, plural: &str, n: u64) -> String {
    catalog()
        .and_then(|c| c.ngettext(singular, plural, n))
        .unwrap_or_else(|| (if n == 1 { singular } else { plural }).to_string())
}

/// Marks a string for extraction without translating it now (static tables); pass the result to `tr`.
pub const fn tr_noop(msgid: &'static str) -> &'static str {
    msgid
}

/// Replaces `{name}` placeholders: `fill(tr("Could not open {name}"), &[("name", &title)])`.
pub fn fill(text: String, values: &[(&str, &str)]) -> String {
    let mut out = text;
    for (name, value) in values {
        out = out.replace(&format!("{{{name}}}"), value);
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::process::Command;

    const PO: &str = r#"msgid ""
msgstr ""
"Content-Type: text/plain; charset=UTF-8\n"
"Plural-Forms: nplurals=3; plural=(n==1 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2);\n"

msgid "Open"
msgstr "Abrir"

msgctxt "menu"
msgid "Open"
msgstr "Abrir (menú)"

msgid "{n} file"
msgid_plural "{n} files"
msgstr[0] "{n} archivo"
msgstr[1] "{n} archivos A"
msgstr[2] "{n} archivos B"

msgid "Untranslated"
msgstr ""
"#;

    fn catalog_from_po() -> Option<Catalog> {
        // msgfmt is only needed by this test; skip quietly when gettext is not installed.
        let dir = std::env::temp_dir().join(format!("pulsar-i18n-test-{}", std::process::id()));
        std::fs::create_dir_all(&dir).ok()?;
        let po = dir.join("t.po");
        let mo = dir.join("t.mo");
        std::fs::write(&po, PO).ok()?;
        let ok = Command::new("msgfmt").arg("-o").arg(&mo).arg(&po).status().ok()?.success();
        let c = if ok { std::fs::read(&mo).ok().and_then(Catalog::parse) } else { None };
        let _ = std::fs::remove_dir_all(&dir);
        c
    }

    #[test]
    fn lookups_context_and_plurals() {
        let Some(c) = catalog_from_po() else { return };
        assert_eq!(c.gettext("Open").as_deref(), Some("Abrir"));
        assert_eq!(c.gettext("menu\u{4}Open").as_deref(), Some("Abrir (menú)"));
        assert_eq!(c.gettext("Untranslated"), None);
        assert_eq!(c.gettext("Missing"), None);
        assert_eq!(c.ngettext("{n} file", "{n} files", 1).as_deref(), Some("{n} archivo"));
        assert_eq!(c.ngettext("{n} file", "{n} files", 3).as_deref(), Some("{n} archivos A"));
        assert_eq!(c.ngettext("{n} file", "{n} files", 11).as_deref(), Some("{n} archivos B"));
    }

    #[test]
    fn plural_expressions() {
        assert_eq!(Plural::eval("n != 1", 1), 0);
        assert_eq!(Plural::eval("n != 1", 5), 1);
        assert_eq!(Plural::eval("n > 1", 0), 0);
        let ru = "n%10==1 && n%100!=11 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2";
        assert_eq!((Plural::eval(ru, 21), Plural::eval(ru, 22), Plural::eval(ru, 25), Plural::eval(ru, 11)), (0, 1, 2, 2));
        assert_eq!(Plural::eval("0", 7), 0);
    }

    #[test]
    fn language_order() {
        let c = candidates(Some("es_ES.UTF-8:fr"), None, None, Some("en_US.UTF-8"));
        assert_eq!(c, vec!["es_ES", "es", "fr", "en_US", "en"]);
        assert!(candidates(None, None, None, Some("C")).is_empty());
        assert_eq!(candidates(None, Some("pt-BR"), None, Some("es")), vec!["pt_BR", "pt"]);
    }

    #[test]
    fn english_fallback_and_fill() {
        assert_eq!(tr("Hello"), "Hello");
        assert_eq!(trc("x", "Hello"), "Hello");
        assert_eq!(ntr("a", "b", 1), "a");
        assert_eq!(ntr("a", "b", 2), "b");
        assert_eq!(fill("Hi {name} {name}".into(), &[("name", "Bo")]), "Hi Bo Bo");
    }

    /// Set PULSAR_I18N_TEST_LOCALEDIR to a tree made by `pulsar-i18n build` to check the shipped catalogue.
    #[test]
    fn built_catalogue_if_available() {
        let Some(dir) = std::env::var_os("PULSAR_I18N_TEST_LOCALEDIR") else { return };
        let langs = candidates(Some("es_ES:fr"), None, None, None);
        let c = load_domain(DOMAIN, &langs, &[PathBuf::from(dir)]).expect("es catalogue");
        assert_eq!(c.gettext("Open").as_deref(), Some("Abrir"));
        assert_eq!(c.ngettext("{n} day", "{n} days", 3).as_deref(), Some("{n} días"));
        assert_eq!(c.gettext("Use \"{query}\" with {engine}").as_deref(), Some("Usar «{query}» con {engine}"));
    }
}
