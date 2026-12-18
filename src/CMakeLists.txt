set(GIANTSRECOMP_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/main.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/app/giantsrecomp_app.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/app/localization.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/app/ambient_occlusion.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/app/color_grade.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/app/soft_shadows.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/app/cube_lut.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/app/game_icon.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/bloom_hook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/game_clock_hook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/intro_skip_hook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/cutscene_skip_hook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/legal_hold_hook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/load_screen_hook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/lzma_hook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/language_region_hook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/nightmare_hook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/step_floor_hook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/fps_motion_hook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/scene_size_hook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/ultrawide_hook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/world_query_hook.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hooks/logic_interp.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/game_ui/button_glyphs.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/game_ui/options_menu.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/game_ui/perf_readout.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/game_ui/portal_picker.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/game_ui/script_menu.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/game_ui/settings_file.cpp
)

if(NOT WIN32)
    list(APPEND GIANTSRECOMP_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/harness/harness.cpp)
endif()

set(GIANTSRECOMP_SOURCES ${GIANTSRECOMP_SOURCES} PARENT_SCOPE)
