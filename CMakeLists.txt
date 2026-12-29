# ACID -- ESP-IDF component.
#
# The one app of the acid firmware kit (crosspad-app.json "kits"): built into
# that image only. In any other kit it is a component with no sources -- every
# kB of an image is a kB of PSRAM. The requirements stay the
# same either way: ESP-IDF reads them in an early pass that does not know the
# kit.
#
# The PC simulator does not read this file: it globs src/*.cpp. The engine
# (AcidModel, AcidDsp, AcidEngine, AcidStore) has no platform code; tests/
# builds it on the host.

set(_acid_srcs "")
set(_acid_kit "full")
if(DEFINED CROSSPAD_FW_KIT)
    set(_acid_kit "${CROSSPAD_FW_KIT}")
endif()
file(READ "${CMAKE_CURRENT_LIST_DIR}/crosspad-app.json" _acid_app_json)
string(JSON _acid_kit_count LENGTH "${_acid_app_json}" kits)
math(EXPR _acid_last "${_acid_kit_count} - 1")
foreach(_i RANGE ${_acid_last})
    string(JSON _k GET "${_acid_app_json}" kits ${_i})
    if(_k STREQUAL _acid_kit)
        file(GLOB _acid_srcs "${CMAKE_CURRENT_LIST_DIR}/src/*.cpp")
    endif()
endforeach()

idf_component_register(
    SRCS ${_acid_srcs}
    REQUIRES
        crosspad-core
        crosspad-gui
        lvgl
)

if(_acid_srcs)
    # WHOLE_ARCHIVE keeps the REGISTER_APP-generated _register_Acid_app()
    # alive through linking -- main calls it via AppRegistry_InitAll().
    # The engine is the render's: -O2 like the rest of the audio path (the
    # firmware is -Os for the PSRAM it costs, main/CMakeLists.txt).
    set_source_files_properties(src/AcidDsp.cpp src/AcidEngine.cpp PROPERTIES COMPILE_OPTIONS -O2)
    if(NOT _acid_kit STREQUAL "acid")
        # A kit with a home screen: the power click goes there.
        target_compile_definitions(${COMPONENT_LIB} PRIVATE ACID_SHARES_KIT=1)
    endif()
    set_property(TARGET ${COMPONENT_LIB} PROPERTY WHOLE_ARCHIVE ON)
endif()
