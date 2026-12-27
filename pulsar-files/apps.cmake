# The Applications folder (F5). appsfolder_core.cpp has no UI; the test links only it and libuikit's i18n.
list(APPEND FILES_APPS_SOURCES appsfolder_core.cpp appsfolder_ui.cpp)
if(PULSAR_FILES_TESTS)
  enable_testing()
  add_executable(apps_test tests/apps_test.cpp appsfolder_core.cpp)
  target_link_libraries(apps_test PRIVATE uikit::uikit)
  add_test(NAME apps_logic COMMAND bash -c
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/make_apps_fixture.sh ${CMAKE_CURRENT_BINARY_DIR}/apps-fx >/dev/null && ${CMAKE_CURRENT_BINARY_DIR}/apps_test ${CMAKE_CURRENT_BINARY_DIR}/apps-fx")
endif()
