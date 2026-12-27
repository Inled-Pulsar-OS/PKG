# Viewer / preview plugin sources (flat names so that the translation scanner finds them) and helper tools.
list(APPEND FILES_VIEWER_SOURCES sandbox.cpp plugin.cpp ocr.cpp ocr_fx.cpp text_layer.cpp doc_view.cpp viewer_window.cpp)

# Helper programs run by Files in the sandbox (see docs/files-plugins.md).
find_package(PkgConfig REQUIRED)
pkg_check_modules(FILES_QPDF QUIET IMPORTED_TARGET libqpdf)
if(FILES_QPDF_FOUND)
  add_executable(pulsar-files-pdftool tools/pulsar-files-pdftool.cpp sandbox.cpp)
  target_link_libraries(pulsar-files-pdftool PRIVATE PkgConfig::FILES_QPDF)
  install(TARGETS pulsar-files-pdftool RUNTIME DESTINATION lib/pulsar-files/plugins/es.inled.files.pdf/libexec)
else()
  message(WARNING "libqpdf not found: the PDF viewer can't save highlights (pulsar-files-pdftool not built)")
endif()

# The viewers as applications of their own: they appear in "Open With" (Files and any GIO program) and in the
# default-apps pickers for the types they open, and run `pulsar-files --viewer <file>` (docs/files-plugins.md).
install(FILES data/pulsar-files-viewer-pdf.desktop data/pulsar-files-viewer-image.desktop DESTINATION share/applications)

add_executable(pulsar-files-imgtool tools/pulsar-files-imgtool.cpp)
target_compile_options(pulsar-files-imgtool PRIVATE -O2)
install(TARGETS pulsar-files-imgtool RUNTIME DESTINATION lib/pulsar-files/plugins/es.inled.files.image/libexec)

if(PULSAR_FILES_TESTS)
  enable_testing()
  add_executable(sandbox_test tests/sandbox_test.cpp sandbox.cpp)
  add_executable(plugin_test tests/plugin_test.cpp plugin.cpp sandbox.cpp)
  add_executable(session_test tests/session_test.cpp plugin.cpp sandbox.cpp)
  add_executable(ocr_test tests/ocr_test.cpp ocr.cpp text_layer.cpp sandbox.cpp)
  foreach(t sandbox_test plugin_test session_test ocr_test)
    target_include_directories(${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${t} PRIVATE uikit::uikit PkgConfig::FINDER_GIO)
  endforeach()
  add_test(NAME sandbox COMMAND sandbox_test)
  add_test(NAME plugin COMMAND plugin_test)
  add_test(NAME ocr_text_layer COMMAND ocr_test)
  add_test(NAME helpers_in_sandbox COMMAND bash -c
    "python3 ${CMAKE_CURRENT_SOURCE_DIR}/tests/gen_testdata.py ${CMAKE_CURRENT_BINARY_DIR}/testdata && PULSAR_FILES_LIBEXEC=${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_BINARY_DIR}/session_test ${CMAKE_CURRENT_BINARY_DIR}/testdata")
  # The PDF helper's own protocol tests (python3 with PIL and cairo, like gen_testdata.py, plus qpdf and poppler).
  if(TARGET pulsar-files-pdftool)
    foreach(t pdf_helper pdf_remove)
      add_test(NAME ${t} COMMAND bash -c
        "python3 ${CMAKE_CURRENT_SOURCE_DIR}/tests/gen_testdata.py ${CMAKE_CURRENT_BINARY_DIR}/testdata-${t} >/dev/null && python3 ${CMAKE_CURRENT_SOURCE_DIR}/tests/${t}_test.py $<TARGET_FILE:pulsar-files-pdftool> ${CMAKE_CURRENT_BINARY_DIR}/testdata-${t}")
    endforeach()
    add_test(NAME viewer_highlight_flow COMMAND bash -c
      "python3 ${CMAKE_CURRENT_SOURCE_DIR}/tests/gen_testdata.py ${CMAKE_CURRENT_BINARY_DIR}/testdata-flow >/dev/null && PDF_REMOVE_KEEP=${CMAKE_CURRENT_BINARY_DIR}/testdata-flow/hl.pdf python3 ${CMAKE_CURRENT_SOURCE_DIR}/tests/pdf_remove_test.py $<TARGET_FILE:pulsar-files-pdftool> ${CMAKE_CURRENT_BINARY_DIR}/testdata-flow >/dev/null && ${CMAKE_CURRENT_SOURCE_DIR}/tests/viewer_flow_test.sh ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_BINARY_DIR}/testdata-flow/hl.pdf")
    set_tests_properties(viewer_highlight_flow PROPERTIES SKIP_RETURN_CODE 77)
  endif()
endif()
