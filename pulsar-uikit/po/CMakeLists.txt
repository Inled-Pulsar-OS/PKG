include(GNUInstallDirs)
# Compiles every po/<lang>.po into <lang>/LC_MESSAGES/pulsar-uikit.mo and installs them under share/locale.
find_program(UIKIT_MSGFMT msgfmt)
if(NOT UIKIT_MSGFMT)
  message(WARNING "uikit: msgfmt not found (gettext); translations will not be built")
  return()
endif()
file(GLOB _uikit_po CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.po)
set(_uikit_mo_all)
foreach(po ${_uikit_po})
  get_filename_component(lang ${po} NAME_WE)
  set(mo ${CMAKE_CURRENT_BINARY_DIR}/locale/${lang}/LC_MESSAGES/pulsar-uikit.mo)
  add_custom_command(OUTPUT ${mo}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/locale/${lang}/LC_MESSAGES
    COMMAND ${UIKIT_MSGFMT} --check-format -o ${mo} ${po}
    DEPENDS ${po} VERBATIM)
  list(APPEND _uikit_mo_all ${mo})
  install(FILES ${mo} DESTINATION ${CMAKE_INSTALL_LOCALEDIR}/${lang}/LC_MESSAGES)
endforeach()
add_custom_target(uikit_translations ALL DEPENDS ${_uikit_mo_all})
