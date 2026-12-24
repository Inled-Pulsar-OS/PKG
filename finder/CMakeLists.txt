cmake_minimum_required(VERSION 3.21)
project(pulsar-finder VERSION 0.2.0 LANGUAGES CXX)
find_package(uikit REQUIRED)
find_package(SDL3 CONFIG REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FINDER_GIO REQUIRED IMPORTED_TARGET gio-2.0 gio-unix-2.0)
pkg_check_modules(FINDER_FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libswscale libswresample libavutil)
pkg_check_modules(FINDER_ARCHIVE REQUIRED IMPORTED_TARGET libarchive)
pkg_check_modules(FINDER_WEBP QUIET IMPORTED_TARGET libwebp)
uikit_app(finder ID es.inled.pulsar.Finder DESKTOP_FILE finder ICON_NAME finder
  SOURCES applications.cpp archives.cpp main.cpp browser.cpp file_icons.cpp file_model.cpp file_ops.cpp
          file_clipboard.cpp file_panels.cpp panels.cpp preview_cache.cpp views.cpp volumes.cpp tag_manager.cpp
          spinner.cpp animated_image.cpp archive_preview.cpp)
target_link_libraries(finder PRIVATE uikit::media SDL3::SDL3 PkgConfig::FINDER_GIO PkgConfig::FINDER_FFMPEG PkgConfig::FINDER_ARCHIVE)
target_link_options(finder PRIVATE "-Wl,--allow-shlib-undefined")
if(FINDER_WEBP_FOUND)
  target_link_libraries(finder PRIVATE PkgConfig::FINDER_WEBP)
  target_compile_definitions(finder PRIVATE UIKIT_HAVE_WEBP=1)
endif()
