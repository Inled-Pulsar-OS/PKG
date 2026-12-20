add_executable(uikit_tests test_main.cpp test_geometry.cpp test_text.cpp test_layout.cpp test_events.cpp
                           test_input_method.cpp test_widgets.cpp test_images.cpp test_settings.cpp test_fonts.cpp
                           test_background.cpp)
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
add_test(NAME uikit_tests COMMAND uikit_tests)
