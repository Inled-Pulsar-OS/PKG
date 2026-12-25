cmake_minimum_required(VERSION 3.21)
project(hello-app VERSION 1.0.0 LANGUAGES CXX)

find_package(uikit REQUIRED)            # provided by the pulsar-uikit package

# Builds the executable, installs it plus data/<ID>.desktop and data/<ID>.svg, and defines UIKIT_DESKTOP_ID.
uikit_app(hello-app ID es.example.HelloApp SOURCES main.cpp)

# Translations: every po/<lang>.po becomes /usr/share/locale/<lang>/LC_MESSAGES/hello-app.mo
find_program(MSGFMT msgfmt)
if(MSGFMT)
  file(GLOB PO_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/po/*.po)
  foreach(po ${PO_FILES})
    get_filename_component(lang ${po} NAME_WE)
    set(mo ${CMAKE_CURRENT_BINARY_DIR}/${lang}/hello-app.mo)
    add_custom_command(OUTPUT ${mo} COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/${lang}
                       COMMAND ${MSGFMT} ${po} -o ${mo} DEPENDS ${po})
    add_custom_target(mo-${lang} ALL DEPENDS ${mo})
    install(FILES ${mo} DESTINATION ${CMAKE_INSTALL_LOCALEDIR}/${lang}/LC_MESSAGES)
  endforeach()
endif()
