cmake_minimum_required(VERSION 3.21)
project(pulsar-system-settings VERSION 0.2.0 LANGUAGES CXX)
find_package(uikit REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SS_GIO REQUIRED IMPORTED_TARGET gio-2.0 gio-unix-2.0)
uikit_app(system-settings ID es.inled.pulsar.Settings DESKTOP_FILE system-settings NO_ICON
  SOURCES main.cpp glib_support.cpp ui.cpp panels.cpp panels_desktop.cpp panels_network.cpp
          panels_devices.cpp panels_input.cpp panels_system.cpp panels_kde.cpp panels_kwin.cpp panels_printing.cpp
          kconfig.cpp)
target_link_libraries(system-settings PRIVATE PkgConfig::SS_GIO)
