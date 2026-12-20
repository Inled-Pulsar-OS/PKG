#include <doctest/doctest.h>

#include <cstdlib>
#include <string>

#include "uikit/i18n.hpp"

using namespace uikit;

// Run with UIKIT_LANGUAGE=ru UIKIT_LOCALEDIR=<tests locale dir>   (see tests/CMakeLists.txt)
TEST_CASE("i18n ru: context, plural forms and fallback") {
    CHECK(i18n::language().rfind("ru", 0) == 0);
    CHECK(i18n::tr("Hello") == "Привет");
    CHECK(i18n::tr("No such string anywhere") == "No such string anywhere");
    CHECK(i18n::trc("menu", "Open") == "Открыть (меню)");
    CHECK(i18n::trc("other", "Open") == "Open");
    CHECK(i18n::ntr("%d file", "%d files", 1) == "%d файл");
    CHECK(i18n::ntr("%d file", "%d files", 2) == "%d файла");
    CHECK(i18n::ntr("%d file", "%d files", 5) == "%d файлов");
    CHECK(i18n::ntr("%d file", "%d files", 11) == "%d файлов");
    CHECK(i18n::ntr("%d file", "%d files", 21) == "%d файл");
    CHECK(i18n::ntr("%d file", "%d files", 22) == "%d файла");
}

// Run with UIKIT_LANGUAGE=es_ES.UTF-8 and the real catalogues built from po/
TEST_CASE("i18n es: shipped catalogue, region fallback and placeholders") {
    CHECK(i18n::language().rfind("es_ES", 0) == 0);
    CHECK(i18n::tr("Cancel") == "Cancelar");
    CHECK(i18n::tr("Settings") != "Settings");
    CHECK(i18n::message("Do you want to force quit “{name}”?", {{"name", "foo"}}).find("foo") != std::string::npos);
}

// Run with UIKIT_LANGUAGE=zh_CN: prefix/suffix rules translate text assembled at run time.
TEST_CASE("i18n zh: prefix and suffix rules") {
    CHECK(i18n::tr("Error: boom") == "错误：boom");
    CHECK(i18n::tr("3 minutes") == "3 分钟");
}
