# Viewer / preview plugin sources (flat names so that the translation scanner finds them) and helper tools.
list(APPEND FILES_VIEWER_SOURCES sandbox.cpp)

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
