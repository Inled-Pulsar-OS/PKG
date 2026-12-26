add_executable(uikit_tests test_main.cpp test_geometry.cpp test_text.cpp test_layout.cpp test_events.cpp
                           test_input_method.cpp test_widgets.cpp test_images.cpp test_settings.cpp test_fonts.cpp
                           test_background.cpp test_i18n.cpp test_glass.cpp test_jelly.cpp)
target_link_libraries(uikit_tests PRIVATE uikit::uikit doctest::doctest uikit_stb)
# The library already compiles stb_image_write's implementation; tests only use the declarations.
target_include_directories(uikit_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
uikit_set_warnings(uikit_tests)
# doctest's registration macros use __COUNTER__, which recent Clang flags under -Wpedantic.
include(CheckCXXCompilerFlag)
check_cxx_compiler_flag(-Wno-c2y-extensions UIKIT_HAS_WNO_C2Y)
if(UIKIT_HAS_WNO_C2Y)
  target_compile_options(uikit_tests PRIVATE -Wno-c2y-extensions)
endif()
uikit_set_sanitizers(uikit_tests)
add_test(NAME uikit_tests COMMAND uikit_tests -tce=i18n\ *)

# gettext: a synthetic Russian catalogue (plurals, contexts) and the shipped catalogues.
find_program(UIKIT_TEST_MSGFMT msgfmt)
if(UIKIT_TEST_MSGFMT)
  set(_loc ${CMAKE_CURRENT_BINARY_DIR}/locale)
  add_custom_command(OUTPUT ${_loc}/ru/LC_MESSAGES/pulsar-uikit.mo
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_loc}/ru/LC_MESSAGES
    COMMAND ${UIKIT_TEST_MSGFMT} -o ${_loc}/ru/LC_MESSAGES/pulsar-uikit.mo ${CMAKE_CURRENT_SOURCE_DIR}/data/ru.po
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/data/ru.po)
  add_custom_target(uikit_test_locale ALL DEPENDS ${_loc}/ru/LC_MESSAGES/pulsar-uikit.mo)
  add_dependencies(uikit_tests uikit_test_locale)
  add_test(NAME uikit_i18n_ru COMMAND uikit_tests -tc=i18n\ ru*)
  set_tests_properties(uikit_i18n_ru PROPERTIES ENVIRONMENT "UIKIT_LANGUAGE=ru;UIKIT_LOCALEDIR=${_loc}")
  add_test(NAME uikit_i18n_es COMMAND uikit_tests -tc=i18n\ es*)
  set_tests_properties(uikit_i18n_es PROPERTIES ENVIRONMENT "UIKIT_LANGUAGE=es_ES.UTF-8;UIKIT_LOCALEDIR=${CMAKE_BINARY_DIR}/po/locale")
  add_test(NAME uikit_i18n_zh COMMAND uikit_tests -tc=i18n\ zh*)
  set_tests_properties(uikit_i18n_zh PROPERTIES ENVIRONMENT "UIKIT_LANGUAGE=zh_CN;UIKIT_LOCALEDIR=${CMAKE_BINARY_DIR}/po/locale")
  # The default run must not trip over the language-specific cases.
  set_tests_properties(uikit_tests PROPERTIES ENVIRONMENT "UIKIT_LANGUAGE=en")
endif()
