if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  return()
endif()

add_executable(pulsar-ui main.cpp ../system_settings/json.cpp)
target_link_libraries(pulsar-ui PRIVATE mayonnaise::mayonnaise)
target_compile_definitions(pulsar-ui PRIVATE MAYO_DESKTOP_ID="os.pulsar.PulsarUI")
mayonnaise_set_warnings(pulsar-ui)
mayonnaise_set_sanitizers(pulsar-ui)

install(TARGETS pulsar-ui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT pulsar_ui)
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/data/os.pulsar.PulsarUI.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications COMPONENT pulsar_ui)
install(FILES ${PROJECT_SOURCE_DIR}/third_party/mygo/LICENSE ${PROJECT_SOURCE_DIR}/third_party/mygo/NOTICE
        DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/pulsar-ui/mygo COMPONENT pulsar_ui)
