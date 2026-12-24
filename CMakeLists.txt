cmake_minimum_required(VERSION 4.2)
project(LethalSlowMo VERSION 0.3.2 LANGUAGES CXX)

# Satu DLL untuk SE 1.5.97 + AE 1.6.x/1.7.x. VR tidak disertakan.
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_SE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_AE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)

add_subdirectory(extern/CommonLibSSE-NG EXCLUDE_FROM_ALL)
# Menyediakan fungsi add_commonlibsse_plugin()
include(extern/CommonLibSSE-NG/cmake/CommonLibSSE.cmake)

add_commonlibsse_plugin(${PROJECT_NAME}
    AUTHOR "TheTyphon001"
    SOURCES
        src/main.cpp
        src/Settings.cpp
        src/SlowMo.cpp
        src/Predict.cpp
        src/Hooks.cpp
        src/UI.cpp
)

target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
# Prevent Windows SDK min/max macros from breaking std::min/std::max.
target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX)
target_include_directories(${PROJECT_NAME} PRIVATE src)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)

# Halaman SKSE Menu Framework selalu ikut dikompilasi (lihat src/MenuAPI.h).
# Tidak perlu SDK, ImGui, atau environment variable.

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /utf-8 /MP /W3)
endif()

# Opsional: set environment variable SKYRIM_MOD_DIR ke folder mod (MO2/Vortex)
# agar DLL otomatis disalin setelah build.
if(DEFINED ENV{SKYRIM_MOD_DIR})
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$ENV{SKYRIM_MOD_DIR}/SKSE/Plugins"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:${PROJECT_NAME}>"
            "$ENV{SKYRIM_MOD_DIR}/SKSE/Plugins/")
endif()
