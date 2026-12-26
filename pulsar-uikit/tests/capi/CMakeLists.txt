# Tests of the C API (libuikit_c). Plain C, no doctest: the "ui" test gets its display from a private Xvfb + D-Bus
# session (tests/isolated-session.sh) so nothing ever opens on the user's desktop.
find_package(Threads REQUIRED)
find_package(Python3 COMPONENTS Interpreter)

add_executable(uikit_c_tests test_capi.c)
set_target_properties(uikit_c_tests PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_compile_options(uikit_c_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_link_libraries(uikit_c_tests PRIVATE uikit_c Threads::Threads)

set(_session ${PROJECT_SOURCE_DIR}/tests/isolated-session.sh)
add_test(NAME uikit_c_ui COMMAND ${_session} $<TARGET_FILE:uikit_c_tests> ui)
set_tests_properties(uikit_c_ui PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "CHECK failed")

# No DISPLAY/WAYLAND_DISPLAY: uikit_app_new must fail with UIKIT_ERR_NO_DISPLAY instead of aborting.
add_test(NAME uikit_c_nodisplay COMMAND ${CMAKE_COMMAND} -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY --unset=SDL_VIDEO_DRIVER
         $<TARGET_FILE:uikit_c_tests> nodisplay)
set_tests_properties(uikit_c_nodisplay PROPERTIES TIMEOUT 30)

# The exported symbols are exactly the uikit_* functions of the header (no C++ leaks, nothing declared but missing).
add_test(NAME uikit_c_symbols COMMAND ${PROJECT_SOURCE_DIR}/tests/capi/check_symbols.sh $<TARGET_FILE:uikit_c>
         ${PROJECT_SOURCE_DIR}/include/uikit/uikit_c.h)

if(Python3_FOUND)
  add_test(NAME uikit_c_icons_in_sync COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/gen_c_icons.py --check)
endif()

# The installed artefacts (header, uikit-c.pc, CMake package) work for an external C consumer.
if(UIKIT_BUILD_C_API AND NOT UIKIT_FETCHED_DEPS)
  add_test(NAME uikit_c_install_consumers COMMAND ${PROJECT_SOURCE_DIR}/tests/capi/check_install.sh ${CMAKE_BINARY_DIR} ${PROJECT_SOURCE_DIR})
  set_tests_properties(uikit_c_install_consumers PROPERTIES TIMEOUT 120)
endif()
