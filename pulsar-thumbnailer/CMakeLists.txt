cmake_minimum_required(VERSION 3.21)
project(pulsar-thumbnailer VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
option(PT_BUILD_TESTS "Register the ctest suite" ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(DEPS REQUIRED IMPORTED_TARGET
  cairo pangocairo glib-2.0 gdk-pixbuf-2.0 poppler-glib librsvg-2.0 libheif libjxl libraw
  libjpeg libpng libzip libxml-2.0
  libavformat libavcodec libavutil libswscale)

add_executable(pulsar-thumbnailer
  src/main.cpp src/common.cpp src/images.cpp src/media.cpp src/cover.cpp src/docrender.cpp
  src/pdf.cpp src/office.cpp src/office_util.cpp src/docx.cpp src/odf.cpp src/rtf.cpp src/msdoc.cpp)
target_compile_definitions(pulsar-thumbnailer PRIVATE PT_VERSION="${PROJECT_VERSION}")
target_compile_options(pulsar-thumbnailer PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fstack-protector-strong -D_FORTIFY_SOURCE=2)
target_link_libraries(pulsar-thumbnailer PRIVATE PkgConfig::DEPS pthread)

install(TARGETS pulsar-thumbnailer RUNTIME DESTINATION bin)
install(FILES data/pulsar-thumbnailer.thumbnailer DESTINATION share/thumbnailers)

if(PT_BUILD_TESTS)
  enable_testing()
  add_test(NAME thumbnailer-suite COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/run.sh $<TARGET_FILE:pulsar-thumbnailer>)
  set_tests_properties(thumbnailer-suite PROPERTIES TIMEOUT 900)
endif()
