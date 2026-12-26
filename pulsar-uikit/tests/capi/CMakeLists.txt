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

# ---- Language bindings (Python, Rust) ---------------------------------------------------------------------------------
# They are generated from uikit_c.h: the generators must be in sync, then each binding runs its own suite against the
# libuikit_c just built. Python needs pytest; Rust needs cargo (offline, no crates beyond the workspace).
if(Python3_FOUND)
  add_test(NAME uikit_bindings_in_sync COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/gen_c_bindings.py --check)
  execute_process(COMMAND ${Python3_EXECUTABLE} -c "import pytest" RESULT_VARIABLE _have_pytest OUTPUT_QUIET ERROR_QUIET)
  if(_have_pytest EQUAL 0)
    add_test(NAME uikit_python_bindings
             COMMAND ${CMAKE_COMMAND} -E env UIKIT_C_LIBRARY=$<TARGET_FILE:uikit_c> LD_LIBRARY_PATH=$<TARGET_FILE_DIR:uikit>
                     ${Python3_EXECUTABLE} -m pytest -q -p no:cacheprovider ${PROJECT_SOURCE_DIR}/bindings/python/tests
             WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/bindings/python)
    set_tests_properties(uikit_python_bindings PROPERTIES TIMEOUT 300)
  else()
    message(STATUS "uikit: pytest not found, Python binding tests not registered")
  endif()
endif()
find_program(UIKIT_CARGO cargo)
if(UIKIT_CARGO)
  add_test(NAME uikit_rust_bindings
           COMMAND ${CMAKE_COMMAND} -E env UIKIT_C_LIB_DIR=$<TARGET_FILE_DIR:uikit_c>
                   LD_LIBRARY_PATH=$<TARGET_FILE_DIR:uikit_c>:$<TARGET_FILE_DIR:uikit>
                   CARGO_TARGET_DIR=${CMAKE_BINARY_DIR}/cargo-target CARGO_NET_OFFLINE=true
                   ${PROJECT_SOURCE_DIR}/tests/isolated-session.sh ${UIKIT_CARGO} test --offline
           WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/bindings/rust)
  set_tests_properties(uikit_rust_bindings PROPERTIES TIMEOUT 600)
else()
  message(STATUS "uikit: cargo not found, Rust binding tests not registered")
endif()
