cmake_minimum_required(VERSION 3.21)
project(uikit VERSION 0.5.0 LANGUAGES C CXX)

set(UIKIT_IS_TOP_LEVEL ${PROJECT_IS_TOP_LEVEL})

option(UIKIT_BUILD_APPS "Build the component gallery" ${UIKIT_IS_TOP_LEVEL})
option(UIKIT_SHARED "Build libuikit as a shared library (apps link it instead of embedding a copy)" ON)
option(UIKIT_BUILD_TESTS "Build uikit tests" ${UIKIT_IS_TOP_LEVEL})
option(UIKIT_BUILD_C_API "Build libuikit_c, the stable C API used by the Python and Rust bindings" ON)
option(UIKIT_BUILD_C_TESTS "Build and register the C API tests (no doctest needed)" ${UIKIT_BUILD_TESTS})
option(UIKIT_USE_SYSTEM_DEPS "Require system packages for SDL3/FreeType/doctest instead of fetching" OFF)
option(UIKIT_VULKAN "Build the Vulkan renderer backend (used when the GPU supports it, else OpenGL)" ON)
option(UIKIT_SANITIZE "Build with AddressSanitizer + UndefinedBehaviorSanitizer" OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

add_link_options(-Wl,--allow-shlib-undefined)
include(UIKitWarnings)
include(UIKitDependencies)
include(Embed)

if(UIKIT_BUILD_TESTS OR UIKIT_BUILD_C_TESTS)
  enable_testing()
endif()

add_subdirectory(third_party)
add_subdirectory(src)
add_subdirectory(po)

if(UIKIT_BUILD_APPS)
  add_subdirectory(applications)
endif()

if(UIKIT_BUILD_TESTS)
  add_subdirectory(tests)
endif()
if(UIKIT_BUILD_C_API AND UIKIT_BUILD_C_TESTS)
  add_subdirectory(tests/capi)
endif()

# Installing a package config only makes sense when our dependencies are themselves installed.
if(NOT UIKIT_FETCHED_DEPS)
  include(UIKitInstall)
else()
  message(STATUS "uikit: install() disabled because dependencies were fetched")
endif()
