cmake_minimum_required(VERSION 3.21)
project(pulsar-system-monitor VERSION 0.2.0 LANGUAGES CXX)
find_package(uikit REQUIRED)
uikit_app(system-monitor ID es.inled.pulsar.SystemMonitor DESKTOP_FILE system-monitor ICON_NAME system-monitor
  SOURCES main.cpp system_stats.cpp process_control.cpp widgets.cpp)
