# Viewer / preview plugin sources (flat names so that the translation scanner finds them) and helper tools.
list(APPEND FILES_VIEWER_SOURCES sandbox.cpp plugin.cpp ocr.cpp text_layer.cpp doc_view.cpp viewer_window.cpp)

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

add_executable(pulsar-files-imgtool tools/pulsar-files-imgtool.cpp)
target_compile_options(pulsar-files-imgtool PRIVATE -O2)
install(TARGETS pulsar-files-imgtool RUNTIME DESTINATION lib/pulsar-files/plugins/es.inled.files.image/libexec)
