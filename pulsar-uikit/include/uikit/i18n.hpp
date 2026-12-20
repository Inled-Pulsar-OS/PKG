#pragma once

// Translation support: gettext catalogues (.mo) read directly, no dependence on the C library's locale database.
//
// English is the source language: msgid == the English text in the code, and a string without translation is
// shown as written. Catalogues live in <localedir>/<lang>/LC_MESSAGES/<domain>.mo. libuikit's own strings and the
// stock application strings are in the "pulsar-uikit" domain; an application can add its own with addDomain().
//
// The language follows UIKIT_LANGUAGE, then LANGUAGE (colon list), LC_ALL, LC_MESSAGES, LANG. "es_ES.UTF-8" is
// tried as es_ES then es. UIKIT_LOCALEDIR adds a search directory (development).

#include <string>
#include <string_view>
#include <utility>

namespace uikit::i18n {

/// Adds a gettext domain (searched after the ones already added). "pulsar-uikit" is always present.
void addDomain(const std::string& domain);

/// Translates `text` (the English source string). Unknown text is returned unchanged.
[[nodiscard]] std::string tr(std::string_view text);

/// Translation with a context (msgctxt) to tell apart identical English strings, e.g. trc("menu", "Open").
[[nodiscard]] std::string trc(std::string_view context, std::string_view text);

/// Plural form for `n` (ngettext). `singular`/`plural` are the English msgids.
[[nodiscard]] std::string ntr(std::string_view singular, std::string_view plural, unsigned long n);

/// tr() followed by replacing `{name}` placeholders.
[[nodiscard]] std::string message(std::string_view key,
                                  std::initializer_list<std::pair<std::string_view, std::string>> values);

/// Language codes being tried, most preferred first (e.g. "es_ES", "es").
[[nodiscard]] const std::string& language();

}  // namespace uikit::i18n
