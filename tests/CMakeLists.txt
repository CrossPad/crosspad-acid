# Host tests for ACID, no board. Build and run:
#   cmake -S tests -B tests/build && cmake --build tests/build && ctest --test-dir tests/build
# acid_engine_test: the sound and the bank file (test_engine.cpp); no LVGL.
# acid_ui_test: the screen (AcidUi.cpp) on LVGL with a buffer for a display and
# a scripted finger: what SAVE and EXPORT WAV tell the player.
# By default LVGL and ArduinoJson are the managed components of the platform
# checkout this repo is a component of (the board's versions); else pass
# -DLVGL_DIR=<path> -DARDUINOJSON_DIR=<path>, else they are fetched.

cmake_minimum_required(VERSION 3.14)
project(crosspad-acid-tests C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(LVGL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../managed_components/lvgl__lvgl"
    CACHE PATH "LVGL source tree (the board builds 9.3.0)")
set(ARDUINOJSON_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../managed_components/bblanchon__ArduinoJson"
    CACHE PATH "ArduinoJson source tree")

include(FetchContent)
include(CTest)

set(_src "${CMAKE_CURRENT_SOURCE_DIR}/../src")

# ---- The engine ----
if(NOT EXISTS "${ARDUINOJSON_DIR}/src/ArduinoJson.h")
    FetchContent_Declare(
        ArduinoJson
        GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git
        GIT_TAG        v7.4.2
        GIT_SHALLOW    TRUE
        SOURCE_SUBDIR  none
    )
    FetchContent_MakeAvailable(ArduinoJson)
    set(ARDUINOJSON_DIR "${arduinojson_SOURCE_DIR}" CACHE PATH "ArduinoJson source tree" FORCE)
endif()
add_executable(acid_engine_test
    test_engine.cpp
    ${_src}/AcidModel.cpp
    ${_src}/AcidDsp.cpp
    ${_src}/AcidEngine.cpp
    ${_src}/AcidStore.cpp
    ${_src}/AcidFeed.cpp
)
target_include_directories(acid_engine_test PRIVATE ${_src} ${ARDUINOJSON_DIR}/src)
target_compile_options(acid_engine_test PRIVATE -Wall -Wextra -O2)
add_test(NAME acid_engine_test COMMAND acid_engine_test)

# ---- The screen ----
if(NOT EXISTS "${LVGL_DIR}/src/lv_init.c")
    FetchContent_Declare(
        lvgl
        GIT_REPOSITORY https://github.com/lvgl/lvgl.git
        GIT_TAG        v9.3.0
        GIT_SHALLOW    TRUE
        SOURCE_SUBDIR  none          # its sources only: built below with tests/lv_conf.h
    )
    FetchContent_MakeAvailable(lvgl)
    set(LVGL_DIR "${lvgl_SOURCE_DIR}" CACHE PATH "LVGL source tree (the board builds 9.3.0)" FORCE)
endif()
file(GLOB_RECURSE _lvgl_srcs "${LVGL_DIR}/src/*.c")
add_library(acid_test_lvgl STATIC ${_lvgl_srcs})
target_compile_definitions(acid_test_lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE)
target_include_directories(acid_test_lvgl PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${LVGL_DIR} ${LVGL_DIR}/src)
target_compile_options(acid_test_lvgl PRIVATE -O1 -w)

add_executable(acid_ui_test
    test_ui.cpp
    ${_src}/AcidUi.cpp
    ${_src}/AcidModel.cpp
)
target_include_directories(acid_ui_test PRIVATE ${_src})
target_compile_options(acid_ui_test PRIVATE -Wall -Wextra -O2)
target_link_libraries(acid_ui_test PRIVATE acid_test_lvgl)
add_test(NAME acid_ui_test COMMAND acid_ui_test)
