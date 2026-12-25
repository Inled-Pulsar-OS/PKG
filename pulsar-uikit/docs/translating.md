# Translating your app

Program and data: [`examples/i18n.cpp`](examples/i18n.cpp), [`examples/po/`](examples/po). Translations use standard
**gettext** catalogues (`.po` source, `.mo` compiled). ![The i18n example in Spanish](examples/screenshots/i18n_es.png)

English is the source language: the `msgid` is the English text
in your code, and a string without translation is shown as written.

## What is translated automatically

The text you give to widget constructors and builders is translated when the widget is created:
`Label("Open")`, `Button("Cancel")`, `MenuItem("Copy")`, `SidebarItem("id", "Music")`, `Toggle("Wi-Fi")`,
`Checkbox("…")`, `TextField("Placeholder")`, `FormRow("Title", …)`, tooltips, segment titles, window titles of
stock dialogs… Literal English text needs **no marker** in the source.

Text that is *not* a literal sentence of yours (file names, user input, numbers, text you already translated) must be
marked `.verbatim()` so it is not looked up again:

```cpp
Label(fileName).verbatim();
Label(i18n::tr("Hello")).verbatim();         // already translated by tr()
```

## Functions (`<uikit/i18n.hpp>`)

| Function | Use |
|---|---|
| `i18n::addDomain("myapp")` | add your catalogue (`myapp.mo`). Call it **before** creating widgets. `"pulsar-uikit"` (stock strings) is always present |
| `i18n::tr("text")` | translate a string built in code |
| `i18n::trc("context", "text")` | disambiguate identical English text (`"verb"`/`"noun"`) via `msgctxt` |
| `i18n::ntr("%d file", "%d files", n)` | plural form for `n`; **you** substitute the number (`snprintf`) |
| `i18n::message("Delete {name}?", {{"name", n}})` | translate, then replace named placeholders |
| `i18n::language()` | the language codes being tried, e.g. `es_ES`, `es` |

Rules for translatable text: whole sentences, never concatenated pieces; named placeholders (`{name}`) so translators
can reorder; plurals with `ntr`; context with `trc`. Do not translate identifiers, file names or log messages.
Strings that already exist in the stock `pulsar-uikit` catalogue (`Open`, `Cancel`, `Settings`…) are translated by it
first, even with a context.

## Workflow with plain gettext tools

```sh
# 1. extract: widget builders and tr()/ntr()/trc()/message() calls
xgettext --from-code=UTF-8 --language=C++ \
         --keyword=Label --keyword=Button --keyword=MenuItem --keyword=Toggle --keyword=Checkbox \
         --keyword=TextField --keyword=SearchField --keyword=FormRow --keyword=SidebarItem:2 \
         --keyword=tr --keyword=ntr:1,2 --keyword=trc:1c,2 --keyword=message \
         --package-name=myapp -o po/myapp.pot src/*.cpp

# 2. a new language (run with a UTF-8 locale, e.g. LANG=C.UTF-8, or msginit writes charset=ASCII)
#    a new language, or update an existing one
msginit --no-translator -l es -i po/myapp.pot -o po/es.po
msgmerge --update po/es.po po/myapp.pot

# 3. compile and install (the app finds /usr/share/locale/<lang>/LC_MESSAGES/<domain>.mo)
msgfmt po/es.po -o /usr/share/locale/es/LC_MESSAGES/myapp.mo
```

Adjust `--keyword` to the constructors you use (`SidebarItem:2` because its title is the second argument). Strings
passed to `.tooltip("…")`, `setTitle` and similar are also translated; add those keywords if you use them.
Pulsar OS's own tool, `i18n/pulsar-i18n` in the PKG repository, does this scan for the stock apps
(`"kind": "uikit"` in `po/i18n.json`); see that repository's `i18n/README.md`.

## Language selection and testing

The language is the first that is set among `UIKIT_LANGUAGE`, `LANGUAGE` (colon list), `LC_ALL`, `LC_MESSAGES`,
`LANG`. `es_ES.UTF-8` is tried as `es_ES` and then `es`. Catalogues are searched in `UIKIT_LOCALEDIR` (for
development), `/usr/share/locale`, and `$XDG_DATA_DIRS/locale`.

```sh
UIKIT_LANGUAGE=es UIKIT_LOCALEDIR=$PWD/locale ./myapp          # try without installing
UIKIT_I18N_DUMP=/tmp/asked.txt ./myapp                          # appends every string the app asked for
```

`UIKIT_I18N_DUMP` is how you find text that never went through the catalogue.

## Packaging

Install every `.mo` under `/usr/share/locale/<lang>/LC_MESSAGES/<domain>.mo` in your package (see
[packaging](packaging.md)). Translate the desktop file with `Name[es]=`, `Comment[es]=` keys.

## Contributing translations to Pulsar OS itself

The stock apps use the same format: edit `<package>/po/<lang>.po` and run `i18n/pulsar-i18n check`; the full guide is
`i18n/README.md` in the PKG repository. The older C++ table headers in `include/uikit/l10n/` are a compatibility shim and
no longer hold strings.
