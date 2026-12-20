cmake_minimum_required(VERSION 3.21)
project(pulsar-ui-runtime VERSION 1.1.0 LANGUAGES CXX)
find_package(uikit REQUIRED)
uikit_app(pulsar-ui ID os.pulsar.PulsarUI NO_ICON SOURCES main.cpp)
