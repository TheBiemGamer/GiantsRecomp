# Player build: what the launcher compiles on the player's PC from a release kit.
# The kit holds the installed ReXGlue SDK (sdk/), the prebuilt app and portal libraries (lib/) and the
# two app sources that include generated headers. Codegen output comes from the player's own default.xex.

cmake_minimum_required(VERSION 3.25)
project(giantsrecomp LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Precompiled headers hold absolute paths and the generated PCH is large; plain compiles are as fast here.
set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON)

# Only the kit's SDK: never one from the player's CMake package registry or system.
set(CMAKE_FIND_USE_PACKAGE_REGISTRY OFF)
set(CMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY OFF)
set(KIT_SDK "${CMAKE_CURRENT_SOURCE_DIR}/sdk")
list(PREPEND CMAKE_PREFIX_PATH "${KIT_SDK}")
set(REXSDK_DIR "" CACHE PATH "Unused in a player build" FORCE)

# Codegen runs at configure time, so one configure and one build produce the game.
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/generated/default/sources.cmake")
    find_program(KIT_REXGLUE rexglue PATHS "${KIT_SDK}/bin" NO_DEFAULT_PATH REQUIRED)
    message(STATUS "Recompiling default.xex")
    execute_process(
        COMMAND "${KIT_REXGLUE}" codegen "${CMAKE_CURRENT_SOURCE_DIR}/giantsrecomp_manifest.toml"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        RESULT_VARIABLE KIT_CODEGEN_RESULT)
    if(NOT KIT_CODEGEN_RESULT EQUAL 0)
        message(FATAL_ERROR "Codegen failed (${KIT_CODEGEN_RESULT})")
    endif()
endif()

include(generated/rexglue.cmake)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/default.xex.sha256" KIT_XEX_HASH_TEXT)
string(REGEX MATCH "^[0-9a-fA-F]+" GIANTSRECOMP_XEX_SHA256 "${KIT_XEX_HASH_TEXT}")

function(kit_static_lib target file)
    add_library(${target} STATIC IMPORTED)
    set_target_properties(${target} PROPERTIES IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/lib/${file}")
endfunction()
if(WIN32)
    set(_a ".lib")
    set(_p "")
else()
    set(_a ".a")
    set(_p "lib")
endif()
kit_static_lib(kit_app ${_p}giantsrecomp_app${_a})
kit_static_lib(kit_verify ${_p}giantsrecomp_verify${_a})
kit_static_lib(kit_portal_rex ${_p}skylanders_portal_rex${_a})
kit_static_lib(kit_portal_core ${_p}skylanders_portal_core${_a})
if(WIN32)
    kit_static_lib(kit_hidapi hidapi.lib)
else()
    kit_static_lib(kit_hidapi libhidapi-libusb.a)
endif()

if(WIN32)
    add_executable(giantsrecompiled WIN32 src/main.cpp src/app/giantsrecomp_app.cpp)
else()
    add_executable(giantsrecompiled src/main.cpp src/app/giantsrecomp_app.cpp)
endif()
rexglue_setup_target(giantsrecompiled GPU_PLUGINS xenos)
target_include_directories(giantsrecompiled PRIVATE src portal)
target_compile_definitions(giantsrecompiled PRIVATE GIANTSRECOMP_XEX_SHA256="${GIANTSRECOMP_XEX_SHA256}")
# Whole archive: hooks in the app library register themselves and nothing else references them.
target_link_libraries(giantsrecompiled PRIVATE
    "$<LINK_LIBRARY:WHOLE_ARCHIVE,kit_app>"
    kit_portal_rex kit_portal_core kit_hidapi kit_verify SDL3::SDL3)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # The runtime library name, so linking needs no libusb development package.
    target_link_libraries(giantsrecompiled PRIVATE -l:libusb-1.0.so.0)
elseif(WIN32)
    target_link_libraries(giantsrecompiled PRIVATE setupapi winusb bcrypt)
endif()

add_custom_command(TARGET giantsrecompiled POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/data"
            "$<TARGET_FILE_DIR:giantsrecompiled>/data")
