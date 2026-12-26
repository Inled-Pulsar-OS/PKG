if(UIKIT_SHARED)
  set(_uikit_type SHARED)
else()
  set(_uikit_type STATIC)
endif()
add_library(uikit ${_uikit_type}
  core/animation.cpp
  core/app.cpp
  core/color.cpp
  core/event_dispatcher.cpp
  core/glass.cpp
  core/motion.cpp
  core/i18n.cpp
  core/json.cpp
  core/layout.cpp
  core/settings.cpp
  core/test_scene.cpp
  core/widget.cpp
  core/window.cpp
  core/window_root.cpp
  platform/portal.cpp
  platform/sdl_audio.cpp
  platform/sdl_platform.cpp
  platform/wayland_drag.cpp
  render/gl.cpp
  render/rhi/gl_device.cpp
  render/rhi/rhi.cpp
  render/font.cpp
  render/font_api.cpp
  render/image_io.cpp
  render/painter.cpp
  render/renderer2d.cpp
  render/text_system.cpp
  render/video_texture.cpp
  theme/theme.cpp
  widgets/appearance_settings.cpp
  widgets/button.cpp
  widgets/control.cpp
  widgets/form.cpp
  widgets/icons.cpp
  widgets/image.cpp
  widgets/label.cpp
  widgets/menu.cpp
  widgets/popup.cpp
  widgets/progress_bar.cpp
  widgets/scroll_physics.cpp
  widgets/scroll_view.cpp
  widgets/segmented_control.cpp
  widgets/sidebar.cpp
  widgets/slider.cpp
  widgets/split_view.cpp
  widgets/text_field.cpp
  widgets/toggle.cpp
  widgets/toolbar.cpp
)
add_library(uikit::uikit ALIAS uikit)
set_target_properties(uikit PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION 0)

target_compile_features(uikit PUBLIC cxx_std_20)
set_target_properties(uikit PROPERTIES CXX_EXTENSIONS OFF)
target_include_directories(uikit
  PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR})
# SDL/GL/FreeType are implementation details: public headers never include them.
target_link_libraries(uikit
  PRIVATE
    uikit_glad  # static: must be exported so installed consumers link it
    $<BUILD_INTERFACE:uikit_stb>
    SDL3::SDL3
    Freetype::Freetype
    OpenGL::GL
    ${CMAKE_DL_LIBS})  # libdbus is dlopen()ed for desktop preferences
uikit_set_warnings(uikit)
uikit_set_sanitizers(uikit)

uikit_embed(uikit
  ${PROJECT_SOURCE_DIR}/shaders/ui.vert
  ${PROJECT_SOURCE_DIR}/shaders/ui.frag
  ${PROJECT_SOURCE_DIR}/shaders/fullscreen.vert
  ${PROJECT_SOURCE_DIR}/shaders/blur_down.frag
  ${PROJECT_SOURCE_DIR}/shaders/blur_up.frag
  ${PROJECT_SOURCE_DIR}/assets/fonts/InterVariable.ttf
  ${PROJECT_SOURCE_DIR}/assets/traffic-lights/close.png
  ${PROJECT_SOURCE_DIR}/assets/traffic-lights/close-hover.png
  ${PROJECT_SOURCE_DIR}/assets/traffic-lights/close-backdrop.png
  ${PROJECT_SOURCE_DIR}/assets/traffic-lights/minimize.png
  ${PROJECT_SOURCE_DIR}/assets/traffic-lights/minimize-hover.png
  ${PROJECT_SOURCE_DIR}/assets/traffic-lights/minimize-backdrop.png
  ${PROJECT_SOURCE_DIR}/assets/traffic-lights/maximize.png
  ${PROJECT_SOURCE_DIR}/assets/traffic-lights/maximize-hover.png
  ${PROJECT_SOURCE_DIR}/assets/traffic-lights/maximize-backdrop.png
)

if(UIKIT_VULKAN)
  target_sources(uikit PRIVATE
    render/rhi/vk_allocator.cpp
    render/rhi/vk_device.cpp
    render/rhi/vk_dmabuf.cpp)
  target_include_directories(uikit SYSTEM PRIVATE ${UIKIT_VULKAN_INCLUDE_DIR})
  target_compile_definitions(uikit PRIVATE UIKIT_HAS_VULKAN=1)
  uikit_embed_spirv(uikit
    ${PROJECT_SOURCE_DIR}/shaders/ui.vert
    ${PROJECT_SOURCE_DIR}/shaders/ui.frag
    ${PROJECT_SOURCE_DIR}/shaders/fullscreen.vert
    ${PROJECT_SOURCE_DIR}/shaders/blur_down.frag
    ${PROJECT_SOURCE_DIR}/shaders/blur_up.frag)
endif()

# Optional compositor blur; ordinary builds retain the opaque material fallback.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(UIKIT_WAYLAND QUIET IMPORTED_TARGET wayland-client)
endif()
find_program(UIKIT_WAYLAND_SCANNER wayland-scanner)
target_sources(uikit PRIVATE platform/wayland_material.cpp)
if(UIKIT_WAYLAND_FOUND AND UIKIT_WAYLAND_SCANNER)
  foreach(protocol ext-background-effect-v1 kos-surface-shape-v1)
    set(xml "${CMAKE_CURRENT_SOURCE_DIR}/platform/protocols/${protocol}.xml")
    set(header "${CMAKE_CURRENT_BINARY_DIR}/${protocol}-client.h")
    set(code "${CMAKE_CURRENT_BINARY_DIR}/${protocol}-protocol.c")
    add_custom_command(OUTPUT "${header}" COMMAND "${UIKIT_WAYLAND_SCANNER}" client-header "${xml}" "${header}" DEPENDS "${xml}")
    add_custom_command(OUTPUT "${code}" COMMAND "${UIKIT_WAYLAND_SCANNER}" private-code "${xml}" "${code}" DEPENDS "${xml}")
    target_sources(uikit PRIVATE "${header}" "${code}")
  endforeach()
  target_include_directories(uikit PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
  target_compile_definitions(uikit PRIVATE UIKIT_WAYLAND_MATERIAL=1)
  target_link_libraries(uikit PRIVATE PkgConfig::UIKIT_WAYLAND)
  set(UIKIT_HAS_WAYLAND_MATERIAL TRUE PARENT_SCOPE)
endif()

# Desktop integration: themed/application icons through GIO + gdk-pixbuf (found on every Pulsar OS system).
find_package(PkgConfig REQUIRED)
pkg_check_modules(UIKIT_DESKTOP IMPORTED_TARGET gio-2.0 gio-unix-2.0 gdk-pixbuf-2.0)
target_sources(uikit PRIVATE desktop/app_icons.cpp)
if(UIKIT_DESKTOP_FOUND)
  target_link_libraries(uikit PRIVATE PkgConfig::UIKIT_DESKTOP)
  target_compile_definitions(uikit PRIVATE UIKIT_HAVE_APP_ICONS=1 UIKIT_HAVE_GIO=1)
endif()

# libuikit_media: FFmpeg-based demuxing/decoding shared by the video player and the file manager previews.
option(UIKIT_MEDIA "Build libuikit_media (needs FFmpeg)" ON)
if(UIKIT_MEDIA)
  pkg_check_modules(UIKIT_FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libswscale libswresample libavutil)
  add_library(uikit_media ${_uikit_type} media/media_player.cpp)
  add_library(uikit::media ALIAS uikit_media)
  set_target_properties(uikit_media PROPERTIES EXPORT_NAME media VERSION ${PROJECT_VERSION} SOVERSION 0)
  target_link_libraries(uikit_media PUBLIC uikit PRIVATE PkgConfig::UIKIT_FFMPEG)
  target_link_options(uikit_media PRIVATE "-Wl,--allow-shlib-undefined")
  target_include_directories(uikit_media PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  uikit_set_warnings(uikit_media)
endif()

# The stable C API (and through it the Python and Rust bindings). Needs the shared libuikit.
if(UIKIT_BUILD_C_API)
  if(UIKIT_SHARED)
    add_subdirectory(capi)
  else()
    message(STATUS "uikit: the C API needs UIKIT_SHARED=ON, skipping")
    set(UIKIT_BUILD_C_API OFF PARENT_SCOPE)
  endif()
endif()
