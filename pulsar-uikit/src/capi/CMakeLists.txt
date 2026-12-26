# libuikit_c: the stable C API (include/uikit/uikit_c.h) over the C++ toolkit.
#
# It is a separate shared object so its soname follows the C ABI (libuikit_c.so.<major>, see docs/bindings/abi-policy.md)
# and not libuikit's C++ ABI. Only uikit_* symbols are exported (uikit_c.map + hidden visibility). It links libuikit
# privately, so it must be shipped and upgraded together with the libuikit of the same pulsar-uikit release.
file(STRINGS ${PROJECT_SOURCE_DIR}/include/uikit/uikit_c.h _abi_major REGEX "^#define UIKIT_C_ABI_VERSION_MAJOR")
file(STRINGS ${PROJECT_SOURCE_DIR}/include/uikit/uikit_c.h _abi_minor REGEX "^#define UIKIT_C_ABI_VERSION_MINOR")
string(REGEX REPLACE ".* ([0-9]+)$" "\\1" _major "${_abi_major}")
string(REGEX REPLACE ".* ([0-9]+)$" "\\1" _minor "${_abi_minor}")
# Cache-internal so cmake/UIKitInstall.cmake (another directory scope) can read them.
set(UIKIT_C_ABI_MAJOR ${_major} CACHE INTERNAL "C ABI major version, from uikit_c.h")
set(UIKIT_C_ABI_MINOR ${_minor} CACHE INTERNAL "C ABI minor version, from uikit_c.h")

add_library(uikit_c SHARED core.cpp widgets.cpp)
add_library(uikit::c ALIAS uikit_c)
set_target_properties(uikit_c PROPERTIES
  EXPORT_NAME c
  OUTPUT_NAME uikit_c
  VERSION ${UIKIT_C_ABI_MAJOR}.${UIKIT_C_ABI_MINOR}.0
  SOVERSION ${UIKIT_C_ABI_MAJOR}
  CXX_EXTENSIONS OFF
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON)
target_compile_features(uikit_c PRIVATE cxx_std_20)
# C callers may pass any integer where an enum is expected; every such argument is range-checked and rejected with
# UIKIT_ERR_INVALID_ARGUMENT, so UBSan's "invalid enum value" report on the load would only flag the check itself.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(uikit_c PRIVATE -fno-sanitize=enum)
endif()
target_include_directories(uikit_c
  PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR})
# The consumer sees only C: libuikit is an implementation detail (no INTERFACE dependency on its headers or ABI).
target_link_libraries(uikit_c PRIVATE uikit)
target_link_options(uikit_c PRIVATE "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/uikit_c.map")
target_compile_definitions(uikit_c PRIVATE UIKIT_VERSION_STRING="${PROJECT_VERSION}")
uikit_set_warnings(uikit_c)
uikit_set_sanitizers(uikit_c)
set_property(TARGET uikit_c APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/uikit_c.map)
