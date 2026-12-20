#pragma once

// Compatibility shim: translation now lives in <uikit/i18n.hpp> (gettext .mo catalogues, see docs/translating.md).

#include <uikit/i18n.hpp>
#include <uikit/ui_translation.hpp>

namespace uikit::l10n {
using i18n::message;
using i18n::tr;
/// No longer needed: widgets translate through the catalogues automatically.
inline void localizeUi() {}
}  // namespace uikit::l10n
