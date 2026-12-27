// uikit::json::Value::parse reads numbers with strtod, which honours LC_NUMERIC: under es_ES, de_DE... ("1,5") the
// text "0.66" or "1798377478," parses as 0. Settings calls setlocale(LC_ALL, "") for the user's formats, so backend
// output is parsed with the C numeric locale on this thread.
#pragma once

#include <locale.h>

#include <string_view>

#include <uikit/json.hpp>

namespace ss {

inline uikit::json::Value parseJson(std::string_view text) {
    locale_t c = newlocale(LC_NUMERIC_MASK, "C", static_cast<locale_t>(nullptr));
    locale_t previous = c ? uselocale(c) : static_cast<locale_t>(nullptr);
    auto v = uikit::json::Value::parse(text);
    if (c) {
        uselocale(previous);
        freelocale(c);
    }
    return v;
}

}  // namespace ss
