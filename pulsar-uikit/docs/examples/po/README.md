Translation workflow for `../i18n.cpp` (see [translating.md](../../translating.md)):

```sh
xgettext --from-code=UTF-8 --language=C++ --keyword=Label --keyword=Button --keyword=MenuItem \
         --keyword=tr --keyword=ntr:1,2 --keyword=trc:1c,2 --keyword=message \
         --package-name=example-i18n -o po/example-i18n.pot i18n.cpp
msgmerge --update po/es.po po/example-i18n.pot                 # or: msginit -l es -i po/example-i18n.pot -o po/es.po
msgfmt po/es.po -o locale/es/LC_MESSAGES/example-i18n.mo       # install into /usr/share/locale/es/LC_MESSAGES/
UIKIT_LANGUAGE=es UIKIT_LOCALEDIR=$PWD/locale ./example-i18n   # try it without installing
```
