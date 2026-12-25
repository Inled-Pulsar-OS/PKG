# Builds every example of the documentation against an installed pulsar-uikit:
#   cmake -S docs/examples -B build/examples -G Ninja && cmake --build build/examples
# Each docs/examples/<name>.cpp is a complete program. check.sh builds them all and takes a screenshot of each
# one in a private headless compositor.
cmake_minimum_required(VERSION 3.21)
project(uikit-examples CXX)
find_package(uikit REQUIRED)
file(GLOB examples CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
foreach(src IN LISTS examples)
  get_filename_component(name ${src} NAME_WE)
  add_executable(example-${name} ${src})
  target_link_libraries(example-${name} PRIVATE uikit::uikit)
endforeach()
# MediaPlayer lives in its own library.
target_link_libraries(example-media_player PRIVATE uikit::media)
