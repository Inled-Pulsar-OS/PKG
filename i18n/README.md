# Translating Pulsar OS

Everything we write is translated with **gettext**: one `.po` file per language, in each package's `po/` folder.
English is the source language: the `msgid` is the English text that appears in the code.

## I just want to translate

1. Pick a package: `i18n/pulsar-i18n list`, and look at `i18n/pulsar-i18n status` to see what is missing.
2. Open `<package>/po/<lang>.po` in [Poedit](https://poedit.net), [Lokalize](https://apps.kde.org/lokalize/) or any
   text editor and fill the empty `msgstr ""` entries. Keep `{name}`, `%s`, `%d`, `%(x)s` exactly as they are.
3. New language? `i18n/pulsar-i18n new-lang pt_BR` creates `po/pt_BR.po` in every package.
4. `i18n/pulsar-i18n check` must say `ok`. Send a pull request. Nothing else is needed.

Language codes are the usual `ll` or `ll_CC` (`es`, `pt_BR`, `zh_CN`, `zh_TW`). Plural rules are in the file header.
Untranslated text stays in English; a partial translation is welcome.

## Developers: what to do in code

| Technology | Mark the text with | Notes |
|---|---|---|
| uikit (C++) | nothing for widget text: `Label("Open")`, `Button("Cancel")` translate by themselves. `i18n::tr("…")`, `i18n::trc("ctx","…")`, `i18n::ntr("1 file","{n} files",n)`, `i18n::message("Hello {name}",{{"name",x}})` for the rest | the stock apps share the `pulsar-uikit` catalogue; a new app adds its own with `i18n::addDomain("my-app")` |
| Python / GTK | `_("…")`, `ngettext("…","…",n)`, `pgettext("ctx","…")` | start of the program, see below |
| GNOME Shell extensions (JS) | `_("…")`, `ngettext(…)` from `Extension` | set `"gettext-domain"` in `metadata.json` |
| Rust | `gettext("…")`, `ngettext(…)` (crate `gettext-rs`) | |
| `.desktop` files | nothing: `Name=`, `GenericName=`, `Comment=`, `Keywords=` are extracted | filled in at package build time |
| Web front-ends | `t("…")` helper over a JSON catalogue generated from the `.po` | see the package's own README |

Rules that make translators' lives possible:

* **Whole sentences, never pieces.** `_("Delete {name}?").format(name=n)` — not `_("Delete") + " " + n + "?"`.
* **Named placeholders**, so translators can reorder: `{name}`, `%(name)s`. Never bare `%s` twice in one string.
* **Plurals with `ngettext`**, never `"file" + ("s" if n != 1 else "")`.
* **Context for ambiguous words**: `pgettext("menu", "Open")` vs. `pgettext("verb", "Open")`.
* A `# TRANSLATORS: explanation` comment on the line above a string is copied into the `.po` for translators.
* Do not translate: identifiers, file names, commands, D-Bus names, log messages. Translate what a person reads.
* Do not build strings from other translated strings with `+`.

### Python

```python
import gettext
_t = gettext.translation("pulsar-firewall", fallback=True)   # finds /usr/share/locale/<lang>/LC_MESSAGES/pulsar-firewall.mo
_ = _t.gettext; ngettext = _t.ngettext; pgettext = _t.pgettext
```

Run it before building any UI. `LANGUAGE`, `LC_ALL`, `LC_MESSAGES` and `LANG` are honoured by the standard library.
For GTK builder files and `Gtk.Builder` use `builder.set_translation_domain("pulsar-firewall")`.

### Adding a package to the system

Create `<package>/po/i18n.json`:

```json
{
  "domain": "pulsar-firewall",
  "sources": [ {"kind": "python", "files": ["usr/lib/pulsaros-firewall/*.py"]} ],
  "desktop": ["usr/share/applications/*.desktop"]
}
```

`kind` is one of `python`, `js`, `c`, `rust`, `vala`, `shell`, `uikit`, `json`. Then:

```
i18n/pulsar-i18n extract <package>      # writes po/<domain>.pot
i18n/pulsar-i18n new-lang es <package>  # and every other language you want
```

Packaging calls `i18n/pulsar-i18n build <package> <staging-dir>`: it compiles the catalogues into
`usr/share/locale/<lang>/LC_MESSAGES/<domain>.mo`, adds `Name[es]=`… to the `.desktop` files and removes `po/`
from the payload. The `.deb` builder (`package-and-deploy.sh`) does this for every package that has a `po/` folder;
in a PKGBUILD add `"$_src/../i18n/pulsar-i18n" build <package> "$pkgdir"` at the end of `package()`.

Commit the `.pot` and the `.po` files, never the `.mo`.

## Maintainers

* `i18n/pulsar-i18n update` after changing strings: regenerates templates and merges them into every language.
* `i18n/pulsar-i18n check` is run by CI (`.github/workflows/i18n.yml`): invalid files, stale templates, broken placeholders.
* AI-assisted first drafts are marked with `# Machine translation: review welcome` at the top of the `.po`; remove
  the line once a native speaker has reviewed the file.
