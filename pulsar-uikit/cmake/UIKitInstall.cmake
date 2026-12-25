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
install(FILES assets/fonts/Inter-LICENSE.txt assets/fonts/OpenRunde-LICENSE.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/uikit/licenses COMPONENT devel)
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
