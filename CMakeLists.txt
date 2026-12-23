cmake_minimum_required(VERSION 4.2)
project(LethalSlowMo VERSION 0.1.0 LANGUAGES CXX)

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

# Optional SKSE Menu Framework integration.
# The SDK is intentionally external: the user already has the runtime framework
# in their MO2 list, while the build needs its ImGui SDK/import library.
set(LETHALSLOWMO_HAS_MENU_FRAMEWORK OFF)
if(DEFINED ENV{SKYRIM_MODS_FOLDER} AND NOT "$ENV{SKYRIM_MODS_FOLDER}" STREQUAL "" AND
   DEFINED ENV{IMGUI_LIB_FOLDER} AND NOT "$ENV{IMGUI_LIB_FOLDER}" STREQUAL "")
    function(addMenuFramework MENU_FRAMEWORK_FOLDER IMGUI_FOLDER)
        # This project is built as a Visual Studio multi-config Release target.
        set(IMGUI_INSTALL_DIR "${IMGUI_FOLDER}/release")
        set(MENU_SUFFIX "")
        set(ImGui_DIR "${IMGUI_INSTALL_DIR}/lib/cmake")
        list(APPEND CMAKE_PREFIX_PATH "${ImGui_DIR}")
        find_package(ImGui CONFIG REQUIRED)
        target_link_libraries(${PROJECT_NAME} PRIVATE ImGui::imgui)

        add_library(SKSEMenuFramework SHARED IMPORTED GLOBAL)
        set_target_properties(SKSEMenuFramework PROPERTIES
            IMPORTED_LOCATION "${MENU_FRAMEWORK_FOLDER}/SKSE Menu Framework${MENU_SUFFIX}/SKSE/Plugins/SKSEMenuFramework.dll"
            IMPORTED_IMPLIB "${MENU_FRAMEWORK_FOLDER}/SKSE Menu Framework${MENU_SUFFIX}/SKSE/Plugins/SKSEMenuFramework.lib"
        )
        target_include_directories(${PROJECT_NAME} PRIVATE
            "${MENU_FRAMEWORK_FOLDER}/SKSE Menu Framework DEV/SKSE/Plugins")
        target_link_libraries(${PROJECT_NAME} PRIVATE SKSEMenuFramework)
    endfunction()

    addMenuFramework("$ENV{SKYRIM_MODS_FOLDER}" "$ENV{IMGUI_LIB_FOLDER}")
    set(LETHALSLOWMO_HAS_MENU_FRAMEWORK ON)
else()
    message(WARNING "SKSE Menu Framework UI disabled: set SKYRIM_MODS_FOLDER and IMGUI_LIB_FOLDER before configuring to enable it.")
endif()

if(LETHALSLOWMO_HAS_MENU_FRAMEWORK)
    target_compile_definitions(${PROJECT_NAME} PRIVATE LETHALSLOWMO_HAS_MENU_FRAMEWORK=1)
else()
    target_compile_definitions(${PROJECT_NAME} PRIVATE LETHALSLOWMO_HAS_MENU_FRAMEWORK=0)
endif()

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
