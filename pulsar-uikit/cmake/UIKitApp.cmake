# uikit_app(<binary> ID <app id> SOURCES <files...> [NO_ICON] [DESKTOP_FILE <name>] [ICON_NAME <name>])
#
# Builds an application against libuikit and installs it with its desktop entry and icon.
# <app id> is the reverse-DNS id (es.inled.pulsar.Calculator): it is the Wayland app_id / X11 class,
# passed to uikit::App through UIKIT_DESKTOP_ID, and names data/<app id>.desktop and data/<app id>.svg.
# DESKTOP_FILE installs the entry under another file name (kept stable so launcher pins survive; the entry
# must carry StartupWMClass=<app id>); ICON_NAME installs the svg a second time under that icon name.
include(GNUInstallDirs)
function(uikit_app name)
  cmake_parse_arguments(APP "NO_ICON" "ID;DESKTOP_FILE;ICON_NAME" "SOURCES" ${ARGN})
  if(NOT APP_DESKTOP_FILE)
    set(APP_DESKTOP_FILE ${APP_ID})
  endif()
  if(NOT APP_ID)
    message(FATAL_ERROR "uikit_app(${name}): ID is required")
  endif()
  add_executable(${name} ${APP_SOURCES})
  target_link_libraries(${name} PRIVATE uikit::uikit)
  target_compile_definitions(${name} PRIVATE UIKIT_DESKTOP_ID="${APP_ID}")
  install(TARGETS ${name} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/data/${APP_ID}.desktop
          DESTINATION ${CMAKE_INSTALL_DATADIR}/applications RENAME ${APP_DESKTOP_FILE}.desktop)
  if(NOT APP_NO_ICON)
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/data/${APP_ID}.svg
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
    if(APP_ICON_NAME)
      install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/data/${APP_ID}.svg
              DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps RENAME ${APP_ICON_NAME}.svg)
    endif()
  endif()
endfunction()
