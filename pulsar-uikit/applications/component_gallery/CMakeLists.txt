add_executable(uikit-gallery main.cpp)
target_link_libraries(uikit-gallery PRIVATE uikit::uikit)
uikit_set_warnings(uikit-gallery)
uikit_set_sanitizers(uikit-gallery)
