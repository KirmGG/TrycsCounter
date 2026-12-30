cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
project(TrycsFrameWindows VERSION 1.2.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(TC_BUILD_TESTS "Build unit tests of the pure logic (no game needed)" OFF)

if (TC_BUILD_TESTS)
    enable_testing()
    foreach (test_name window_math_test probe_planner_test precision_test macro_test border_bands_test known_runs_test trace_file_test run_edit_test correction_search_test block_spread_test run_merge_test area_reach_test colour_name_test window_finder_test hold_search_test note_text_test noclip_fit_test)
        add_executable(${test_name} tests/${test_name}.cpp)
        # The tests are made of asserts: they stay on in a release build.
        target_compile_options(${test_name} PRIVATE -UNDEBUG)
        add_test(NAME ${test_name} COMMAND ${test_name})
    endforeach()
    return()
endif()

add_library(${PROJECT_NAME} SHARED
    src/Analysis.cpp
    src/AreaBlocks.cpp
    src/BorderSearch.cpp
    src/Cbf.cpp
    src/Common.cpp
    src/DeepCount.cpp
    src/Display.cpp
    src/Errors.cpp
    src/FindWindow.cpp
    src/Graph.cpp
    src/Hitborders.cpp
    src/LayoutMode.cpp
    src/Library.cpp
    src/LiveCounter.cpp
    src/LStar.cpp
    src/Macros.cpp
    src/Menu.cpp
    src/NoclipFit.cpp
    src/NoteEditor.cpp
    src/Recording.cpp
    src/ReplayFixes.cpp
    src/Replay.cpp
    src/Results.cpp
    src/RunMerging.cpp
    src/RunEditor.cpp
    src/Trace.cpp
    src/Training.cpp
    src/Ui.cpp
    src/Update.cpp
    src/hooks/BaseLayerHooks.cpp
    src/hooks/MenuHooks.cpp
    src/hooks/EditorHooks.cpp
    src/hooks/InputHooks.cpp
    src/hooks/ObjectHooks.cpp
    src/hooks/PauseHooks.cpp
    src/hooks/PlayLayerHooks.cpp
    src/hooks/SchedulerHooks.cpp
)

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "GEODE_SDK is not set. Run: geode sdk install")
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)
setup_geode_mod(${PROJECT_NAME})

# Argon confirms GD accounts for the level database. GD 2.2081 (Geode 5) builds it into the mod;
# on GD 2.2091 (Geode 6) it is the mod dankmeme.argon, a dependency in mod.json.
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/mod.json TC_MOD_JSON)
string(JSON TC_GEODE_VERSION GET "${TC_MOD_JSON}" geode)
if (TC_GEODE_VERSION VERSION_LESS 6)
    CPMAddPackage("gh:GlobedGD/argon@1.5.1")
    target_link_libraries(${PROJECT_NAME} argon)
    target_compile_definitions(${PROJECT_NAME} PRIVATE TC_ARGON_V1)
endif()

# iOS does not load a dylib without a code signature, so it is signed ad hoc
# before Geode packages it.
if (IOS)
    find_program(TC_CODESIGN codesign)
    if (TC_CODESIGN)
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND ${TC_CODESIGN} --force --sign - --identifier trycs.counter $<TARGET_FILE:${PROJECT_NAME}>
            COMMENT "Signing the iOS dylib")
    else()
        message(WARNING "codesign not found: the iOS dylib stays unsigned and iOS will not load it")
    endif()
endif()
