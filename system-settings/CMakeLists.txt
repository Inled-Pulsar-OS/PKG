cmake_minimum_required(VERSION 3.21)
project(pulsar-system-settings VERSION 0.2.0 LANGUAGES CXX)
find_package(uikit REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SS_GIO REQUIRED IMPORTED_TARGET gio-2.0 gio-unix-2.0)
include(GNUInstallDirs)

# Mutter's display configuration and the remembered layouts: shared by the panel, the daemon and the tests.
# Parsers of the backends the Performance, Ad Blocker, Firewall and VPN panels talk to (no UI: the tests use them).
add_library(ss_backends STATIC optimizer_model.cpp adblock_model.cpp firewall_model.cpp vpn_model.cpp)
target_link_libraries(ss_backends PUBLIC uikit::uikit)
target_include_directories(ss_backends PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(ss_backends PUBLIC cxx_std_20)

add_library(ss_display STATIC display_model.cpp display_profiles.cpp glib_support.cpp)
target_link_libraries(ss_display PUBLIC uikit::uikit PkgConfig::SS_GIO)
target_include_directories(ss_display PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(ss_display PUBLIC cxx_std_20)

# Settings search: the matcher and the rows each panel declares (search_rows_*.cpp). No uikit dependency; compiled
# straight into the app and the tests so the static registrars are never dropped by the linker.
file(GLOB SS_SEARCH_ROWS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/search_rows_*.cpp)
set(SS_SEARCH_SOURCES search.cpp ${SS_SEARCH_ROWS})

uikit_app(system-settings ID es.inled.pulsar.Settings DESKTOP_FILE system-settings NO_ICON
  SOURCES main.cpp ui.cpp panels.cpp panels_desktop.cpp panels_circle.cpp panels_drivers.cpp panels_network.cpp
          panels_devices.cpp panels_input.cpp panels_system.cpp panels_kde.cpp panels_kwin.cpp panels_printing.cpp panels_optimizer.cpp panels_adblock.cpp panels_firewall.cpp panels_vpn.cpp
          kconfig.cpp arrangement.cpp)
target_sources(system-settings PRIVATE search_ui.cpp ${SS_SEARCH_SOURCES})
target_link_libraries(system-settings PRIVATE ss_display ss_backends)

# The firewall's "Allow incoming connections?" window (started by the pulsaros-firewall watcher).
add_executable(firewall-prompt firewall_prompt.cpp firewall_model.cpp)
target_link_libraries(firewall-prompt PRIVATE ss_display ss_backends)
install(TARGETS firewall-prompt RUNTIME DESTINATION lib/system-settings)

# Keeps display layouts without the Settings window open (GNOME session autostart).
add_executable(pulsar-display-daemon display_daemon.cpp)
target_link_libraries(pulsar-display-daemon PRIVATE ss_display)
install(TARGETS pulsar-display-daemon RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/pulsar-display-daemon.desktop DESTINATION /etc/xdg/autostart)

# Tests: cmake -DSYSTEM_SETTINGS_BUILD_TESTS=ON, then ctest. display_probe needs a Mutter session (see tests/).
option(SYSTEM_SETTINGS_BUILD_TESTS "Build the display logic tests" OFF)
if(SYSTEM_SETTINGS_BUILD_TESTS)
  enable_testing()
  add_executable(display_tests tests/test_display.cpp arrangement.cpp)
  target_link_libraries(display_tests PRIVATE ss_display)
  add_test(NAME display_tests COMMAND display_tests)
  add_executable(backend_tests tests/test_backends.cpp)
  target_link_libraries(backend_tests PRIVATE ss_backends)
  target_compile_definitions(backend_tests PRIVATE SS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME backend_tests COMMAND backend_tests)
  add_executable(search_tests tests/test_search.cpp ${SS_SEARCH_SOURCES})
  target_compile_features(search_tests PRIVATE cxx_std_20)
  target_compile_definitions(search_tests PRIVATE SS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME search_tests COMMAND search_tests)
  add_executable(display_probe tests/display_probe.cpp)
  target_link_libraries(display_probe PRIVATE ss_display)
  # Needs mutter and dbus-run-session (exit status 77 = skipped); runs in a private headless Mutter session.
  add_test(NAME display_headless_mutter COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/run-headless.sh ${CMAKE_BINARY_DIR})
  set_tests_properties(display_headless_mutter PROPERTIES SKIP_RETURN_CODE 77)
endif()
