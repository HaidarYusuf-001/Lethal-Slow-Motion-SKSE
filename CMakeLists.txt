cmake_minimum_required(VERSION 4.2)
project(LethalSlowMo VERSION 0.16.0 LANGUAGES CXX)

# One DLL for SE 1.5.97 + AE 1.6.x/1.7.x. VR is not included.
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_SE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_AE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)

add_subdirectory(extern/CommonLibSSE-NG EXCLUDE_FROM_ALL)
# Provides add_commonlibsse_plugin()
include(extern/CommonLibSSE-NG/cmake/CommonLibSSE.cmake)

add_commonlibsse_plugin(${PROJECT_NAME}
    AUTHOR "TheTyphon001"
    SOURCES
        src/main.cpp
        src/Settings.cpp
        src/Sequence.cpp
        src/FreeflowSync.cpp
        src/FreeflowRules.cpp
        src/Atmosphere.cpp
        src/Cinematic.cpp
        src/Focus.cpp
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

# The SKSE Menu Framework page is always compiled in (see src/MenuAPI.h).
# No SDK, ImGui, or environment variable is needed.

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /utf-8 /MP /W3)
endif()

# Optional: set the SKYRIM_MOD_DIR environment variable to a mod folder (MO2/Vortex)
# to copy the DLL there automatically after each build.
if(DEFINED ENV{SKYRIM_MOD_DIR})
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$ENV{SKYRIM_MOD_DIR}/SKSE/Plugins"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:${PROJECT_NAME}>"
            "$ENV{SKYRIM_MOD_DIR}/SKSE/Plugins/")
endif()
