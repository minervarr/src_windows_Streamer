# gui/ — the desktop (Windows) interface of Streamer (Vulkan/vk_canvas). It is this platform's own: the interface is NOT
# shared between desktop and phone (doc_Streamer/UI_REDESIGN.tex). It uses the presenters and the backend of
# src_Streamer (target streamer_core) and nothing else of it.
#
# STREAMER_ROOT is the root of THIS repository (assets/fonts lives here). VK_CANVAS_DIR / FONT_ENGINE_DIR and the
# glue directory are set by the top-level CMakeLists.txt.
set(STREAMER_ROOT   ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(VK_CANVAS_ROOT  ${VK_CANVAS_DIR})
set(APP_SHELL_ROOT  ${VK_CANVAS_DIR}/app_shell)

add_subdirectory(${VK_CANVAS_ROOT} ${CMAKE_BINARY_DIR}/vk_canvas_core)

# app_shell: the application shell (window, pump, input, file locations, text size, orientation).
set(APP_SHELL_APP_NAME     "streamer"        CACHE STRING "" FORCE)
set(APP_SHELL_WIN_CLASS    "StreamerMain"    CACHE STRING "" FORCE)
set(APP_SHELL_WINDOW_TITLE "streamer"        CACHE STRING "" FORCE)
set(APP_SHELL_APP_ID       "io.nava.streamer" CACHE STRING "" FORCE)
add_subdirectory(${APP_SHELL_ROOT} ${CMAKE_BINARY_DIR}/app_shell_build)

# The text-size floor, generated from OUR fonts (app_shell recipe; the list must be exactly what src/fonts.cc opens).
# It builds and runs a host tool, so the Android build copies the committed result instead.
include(AppShellMinTextSize)
app_shell_generate_min_text_size(
        ${STREAMER_ROOT}/assets/fonts/newcomputermodern/NewCM10-Book.otf
        ${STREAMER_ROOT}/assets/fonts/newcomputermodern/NewCM10-Bold.otf
        ${STREAMER_ROOT}/assets/fonts/newcomputermodern/NewCM10-BookItalic.otf
        ${STREAMER_ROOT}/assets/fonts/fandol/FandolSong-Regular.otf
        ${STREAMER_ROOT}/assets/fonts/fandol/FandolSong-Bold.otf
        ${STREAMER_ROOT}/assets/fonts/haranoaji/HaranoAjiMincho-Regular.otf
        ${STREAMER_ROOT}/assets/fonts/haranoaji/HaranoAjiMincho-Bold.otf
        ${STREAMER_ROOT}/assets/fonts/unfonts-core/UnBatang.ttf
        ${STREAMER_ROOT}/assets/fonts/unfonts-core/UnBatangBold.ttf)

include(${VK_CANVAS_ROOT}/cmake/VceShaders.cmake)

# Shaders and fonts are written where the program reads them at run time.
# FileAssetReader reads <exe dir>/assets/.
set(GUI_ASSETS_DIR ${CMAKE_CURRENT_BINARY_DIR}/assets)

vce_compile_slang(gui_shared_shaders ${GUI_ASSETS_DIR}/shaders ${FONT_ENGINE_DIR}/shaders_src
    text_vert text_frag glyph_area glyph_resolve)
vce_compile_slang_stage(gui_compute_shaders ${GUI_ASSETS_DIR}/shaders ${VK_CANVAS_ROOT}/shaders_src compute
    tiling coverage)
vce_compile_slang(gui_shaders ${GUI_ASSETS_DIR}/shaders ${VK_CANVAS_ROOT}/shaders_src
    composite_vert composite_frag overlay_vert overlay_frag image_vert image_frag shape_vert shape_frag)

if(NOT STREAMER_GLUE_WINDOWS_DIR)
    message(FATAL_ERROR "STREAMER_GLUE_WINDOWS_DIR is not set (the top-level CMakeLists.txt passes glue/windows).")
endif()
set(_gui_host_sources ${STREAMER_GLUE_WINDOWS_DIR}/win32_platform.cc)
add_subdirectory(${STREAMER_GLUE_WINDOWS_DIR}/host ${CMAKE_BINARY_DIR}/app_shell_win32)

# The executable lands next to its assets/ (single-config and multi-config generators alike).
foreach(_cfg "" _DEBUG _RELEASE _RELWITHDEBINFO _MINSIZEREL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY${_cfg} ${CMAKE_CURRENT_BINARY_DIR})
endforeach()

set(_gui_sources
    src/gui_main.cc
    src/streamer_app.cc
    src/fonts.cc
    src/library_view.cc
    src/downloads_view.cc
    src/signin_view.cc
    src/table_apa.cc
    src/views.cc
    ${_gui_host_sources}
)
add_executable(streamer_gui WIN32 ${_gui_sources})
add_dependencies(streamer_gui gui_shared_shaders gui_compute_shaders gui_shaders)

target_include_directories(streamer_gui PRIVATE ${VK_CANVAS_ROOT}/app_shell ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(streamer_gui PRIVATE vk_canvas_engine vk_canvas_text vk_canvas_ui streamer_core app_shell)
# app_shell's ui_metrics.cc includes the header generated above: the consumer owns the font list, so the order.
add_dependencies(app_shell generate_ui_min_text_size)
target_include_directories(streamer_gui PRIVATE ${STREAMER_GLUE_WINDOWS_DIR})
target_link_libraries(streamer_gui PRIVATE app_shell_win32 user32 ole32 shell32)
if(MSVC)
    target_compile_options(streamer_gui PRIVATE /utf-8)
endif()

# Fonts alongside the shaders, wherever those went (GUI_ASSETS_DIR).
add_custom_command(TARGET streamer_gui POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${GUI_ASSETS_DIR}/fonts
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${STREAMER_ROOT}/assets/fonts/newcomputermodern/NewCM10-Book.otf
        ${STREAMER_ROOT}/assets/fonts/newcomputermodern/NewCM10-Bold.otf
        ${STREAMER_ROOT}/assets/fonts/newcomputermodern/NewCM10-BookItalic.otf
        ${STREAMER_ROOT}/assets/fonts/fandol/FandolSong-Regular.otf
        ${STREAMER_ROOT}/assets/fonts/fandol/FandolSong-Bold.otf
        ${STREAMER_ROOT}/assets/fonts/haranoaji/HaranoAjiMincho-Regular.otf
        ${STREAMER_ROOT}/assets/fonts/haranoaji/HaranoAjiMincho-Bold.otf
        ${STREAMER_ROOT}/assets/fonts/unfonts-core/UnBatang.ttf
        ${STREAMER_ROOT}/assets/fonts/unfonts-core/UnBatangBold.ttf
        ${GUI_ASSETS_DIR}/fonts/
)
