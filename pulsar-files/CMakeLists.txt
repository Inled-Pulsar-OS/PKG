cmake_minimum_required(VERSION 3.21)
project(pulsar-files VERSION 0.2.0 LANGUAGES CXX)
find_package(uikit REQUIRED)
find_package(SDL3 CONFIG REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FINDER_GIO REQUIRED IMPORTED_TARGET gio-2.0 gio-unix-2.0)
pkg_check_modules(FINDER_FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libswscale libswresample libavutil)
pkg_check_modules(FINDER_ARCHIVE REQUIRED IMPORTED_TARGET libarchive)
pkg_check_modules(FINDER_WEBP QUIET IMPORTED_TARGET libwebp)
# Viewer / preview plugins (F1-F4) and the Applications folder (F5): each group has its own list so that
# the two can be extended independently.
set(FILES_VIEWER_SOURCES)
set(FILES_APPS_SOURCES)
include(${CMAKE_CURRENT_SOURCE_DIR}/viewer.cmake OPTIONAL)  # defines FILES_VIEWER_SOURCES (+ helper tools)
include(${CMAKE_CURRENT_SOURCE_DIR}/apps.cmake OPTIONAL)    # defines FILES_APPS_SOURCES
uikit_app(pulsar-files ID es.inled.pulsar.Files DESKTOP_FILE pulsar-files ICON_NAME pulsar-files
  SOURCES applications.cpp archives.cpp main.cpp browser.cpp file_icons.cpp file_model.cpp file_ops.cpp
          file_clipboard.cpp file_panels.cpp panels.cpp preview_cache.cpp views.cpp volumes.cpp tag_manager.cpp
          spinner.cpp animated_image.cpp archive_preview.cpp
          ${FILES_VIEWER_SOURCES} ${FILES_APPS_SOURCES})
target_link_libraries(pulsar-files PRIVATE uikit::media SDL3::SDL3 PkgConfig::FINDER_GIO PkgConfig::FINDER_FFMPEG PkgConfig::FINDER_ARCHIVE)
target_link_options(pulsar-files PRIVATE "-Wl,--allow-shlib-undefined")
if(FINDER_WEBP_FOUND)
  target_link_libraries(pulsar-files PRIVATE PkgConfig::FINDER_WEBP)
  target_compile_definitions(pulsar-files PRIVATE UIKIT_HAVE_WEBP=1)
endif()

if(PULSAR_FILES_TESTS)
  enable_testing()
  # "Open With" and the viewers' desktop entries: the whole application minus main(), so file_model and friends link.
  add_executable(openwith_test tests/openwith_test.cpp
    applications.cpp archives.cpp browser.cpp file_icons.cpp file_model.cpp file_ops.cpp file_clipboard.cpp file_panels.cpp
    panels.cpp preview_cache.cpp views.cpp volumes.cpp tag_manager.cpp spinner.cpp animated_image.cpp archive_preview.cpp
    ${FILES_VIEWER_SOURCES} ${FILES_APPS_SOURCES})
  target_include_directories(openwith_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_definitions(openwith_test PRIVATE UIKIT_DESKTOP_ID="es.inled.pulsar.Files")
  if(FINDER_WEBP_FOUND)
    target_link_libraries(openwith_test PRIVATE PkgConfig::FINDER_WEBP)
    target_compile_definitions(openwith_test PRIVATE UIKIT_HAVE_WEBP=1)
  endif()
  target_link_libraries(openwith_test PRIVATE uikit::uikit uikit::media SDL3::SDL3 PkgConfig::FINDER_GIO PkgConfig::FINDER_FFMPEG PkgConfig::FINDER_ARCHIVE)
  add_test(NAME openwith COMMAND openwith_test ${CMAKE_CURRENT_SOURCE_DIR}/data)
  # Every tooltip has a Spanish translation (needs the uikit catalogue next to this tree; skipped without msgfmt).
  add_executable(tips_test tests/tips_test.cpp)
  target_link_libraries(tips_test PRIVATE uikit::uikit)
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../pulsar-uikit/po/es.po)
    add_test(NAME tooltips_translated COMMAND bash -c
      "set -e; d=${CMAKE_CURRENT_BINARY_DIR}/tips-locale; mkdir -p $d/es/LC_MESSAGES; msgfmt -o $d/es/LC_MESSAGES/pulsar-uikit.mo ${CMAKE_CURRENT_SOURCE_DIR}/../pulsar-uikit/po/es.po; UIKIT_LANGUAGE=en $<TARGET_FILE:tips_test> dump $d/en.txt; UIKIT_LANGUAGE=es UIKIT_LOCALEDIR=$d $<TARGET_FILE:tips_test> compare $d/en.txt")
  endif()
endif()
