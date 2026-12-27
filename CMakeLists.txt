cmake_minimum_required(VERSION 3.22)
project(streamer_windows LANGUAGES C CXX)

# Desktop interface (Windows) of Streamer. src_Streamer (a submodule, named like its repository) is the backend and the presenters
# (target streamer_core); everything that draws is in gui/ of THIS repository (doc_Streamer/UI_REDESIGN.tex).
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
get_property(_multi GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT CMAKE_BUILD_TYPE AND NOT _multi)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Bundled first-party library (submodule named like its repository); it nests src_VulkanFontEngine.
set(VK_CANVAS_DIR   "${CMAKE_CURRENT_LIST_DIR}/third_party/src_VkCanvasLbLaw" CACHE PATH "src_VkCanvasLbLaw (submodule)")
set(FONT_ENGINE_DIR "${VK_CANVAS_DIR}/src_VulkanFontEngine" CACHE PATH "src_VulkanFontEngine (nested in src_VkCanvasLbLaw)")

# Window glue of this platform: this repository's own copy (recipe doc_VkCanvasLbLaw/recipes/RECIPE_WINDOWS_WIN32.tex).
set(STREAMER_GLUE_WINDOWS_DIR "${CMAKE_CURRENT_LIST_DIR}/glue/windows" CACHE PATH "Win32 glue (win32_platform.cc, host/)")
set(FONT_ENGINE_TEST_DIR "${CMAKE_CURRENT_LIST_DIR}/../test_VulkanFontEngine" CACHE PATH "test_VulkanFontEngine checkout (tools/min_text_size)")

# The backend and the presenters (no drawing): target streamer_core.
add_subdirectory(src_Streamer ${CMAKE_BINARY_DIR}/program)
add_subdirectory(gui)
