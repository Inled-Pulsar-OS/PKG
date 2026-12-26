include(GNUInstallDirs)
if(TARGET uikit_media)
  set(_uikit_media_target uikit_media)
endif()
include(CMakePackageConfigHelpers)

install(TARGETS uikit uikit_glad ${_uikit_media_target}
  EXPORT uikitTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT devel
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT devel
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT devel
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY include/uikit DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} COMPONENT devel)
install(FILES assets/fonts/Inter-LICENSE.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/uikit/licenses COMPONENT devel)
install(FILES third_party/mygo/LICENSE third_party/mygo/NOTICE
        DESTINATION ${CMAKE_INSTALL_DATADIR}/uikit/licenses/mygo COMPONENT devel)

install(FILES cmake/UIKitApp.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/uikit COMPONENT devel)

install(EXPORT uikitTargets
  NAMESPACE uikit::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/uikit
  COMPONENT devel)

configure_package_config_file(cmake/uikitConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/uikitConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/uikit)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/uikitConfigVersion.cmake
  COMPATIBILITY SameMinorVersion)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/uikitConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/uikitConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/uikit
  COMPONENT devel)

# The stable C API: libuikit_c.so.<abi major>, its header (installed with include/uikit above), a pkg-config file
# (uikit-c.pc) and an independent CMake package (uikit-c) that provides uikit::c. See docs/bindings/.
if(TARGET uikit_c)
  install(TARGETS uikit_c
    EXPORT uikitCTargets
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT devel
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(EXPORT uikitCTargets
    NAMESPACE uikit::
    FILE uikit-cTargets.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/uikit-c
    COMPONENT devel)
  configure_package_config_file(cmake/uikit-cConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/uikit-cConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/uikit-c)
  # The package version is the C ABI version: find_package(uikit-c 1.0) accepts any 1.x >= 1.0.
  write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/uikit-cConfigVersion.cmake
    VERSION ${UIKIT_C_ABI_MAJOR}.${UIKIT_C_ABI_MINOR}.0
    COMPATIBILITY SameMajorVersion)
  install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/uikit-cConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/uikit-cConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/uikit-c
    COMPONENT devel)
  configure_file(cmake/uikit-c.pc.in ${CMAKE_CURRENT_BINARY_DIR}/uikit-c.pc @ONLY)
  install(FILES ${CMAKE_CURRENT_BINARY_DIR}/uikit-c.pc
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
    COMPONENT devel)
endif()
