cmake_minimum_required(VERSION 3.21)
project(pulsar-calculator VERSION 0.2.0 LANGUAGES CXX)
find_package(uikit REQUIRED)
uikit_app(calculator ID es.inled.pulsar.Calculator DESKTOP_FILE calculator NO_ICON SOURCES main.cpp calculator_view.cpp engine.cpp)
