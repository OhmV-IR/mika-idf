# Windowless PC build of the LVGL UI. Driven by ../check.py, not part of the firmware build.
cmake_minimum_required(VERSION 3.20)
project(ui_check_sim C)
include(FetchContent)

get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(TOOL "${CMAKE_CURRENT_LIST_DIR}/..")
set(UI_DIR "${REPO}/main/ui" CACHE PATH "UI sources to render")
set(CMAKE_C_STANDARD 11)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "Build 32-bit (-A Win32 or -m32) so LVGL heap use matches the ESP32")
endif()

# --- LVGL settings: taken from the firmware's sdkconfig so they cannot drift ---
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${REPO}/sdkconfig")
file(STRINGS "${REPO}/sdkconfig" LV_LINES REGEX "^CONFIG_LV_")
set(CONF "/* Generated from sdkconfig */\n#pragma once\n")
foreach(line IN LISTS LV_LINES)
  string(REGEX MATCH "^([A-Z0-9_]+)=(.*)$" _ "${line}")
  set(value "${CMAKE_MATCH_2}")
  if(value STREQUAL "y")
    set(value 1)
  endif()
  string(APPEND CONF "#define ${CMAKE_MATCH_1} ${value}\n")
endforeach()
# LVGL's default assert handler loops forever; exit with an error instead.
string(APPEND CONF "void ui_sim_assert(const char * file, int line);\n"
                   "#define LV_ASSERT_HANDLER ui_sim_assert(__FILE__, __LINE__);\n")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/conf/ui_sim_lv_conf.h" CONTENT "${CONF}" @ONLY)

# --- LVGL: the firmware's copy if present, otherwise the same release ---
set(LVGL_DIR "${REPO}/managed_components/lvgl__lvgl")
if(NOT EXISTS "${LVGL_DIR}/lvgl.h")
  FetchContent_Declare(lvgl_src URL https://github.com/lvgl/lvgl/archive/refs/tags/v8.3.11.tar.gz
                       URL_HASH SHA256=83b7325a4b78cbb19a39f3ac75346c8086926d7faeab5ff2d825c20da0bbdb46
                       SOURCE_SUBDIR none)
  FetchContent_MakeAvailable(lvgl_src)
  set(LVGL_DIR "${lvgl_src_SOURCE_DIR}")
endif()
file(GLOB_RECURSE LVGL_SOURCES "${LVGL_DIR}/src/*.c")
add_library(lvgl STATIC ${LVGL_SOURCES})
target_include_directories(lvgl PUBLIC "${LVGL_DIR}" "${LVGL_DIR}/src" "${CMAKE_BINARY_DIR}/conf")
target_compile_definitions(lvgl PUBLIC
  LV_CONF_KCONFIG_EXTERNAL_INCLUDE="ui_sim_lv_conf.h" UI_SIM=1 _CRT_SECURE_NO_WARNINGS)
if(MSVC)
  target_compile_options(lvgl PUBLIC /utf-8 /MP /wd5287 PRIVATE /w)
else()
  target_link_libraries(lvgl PUBLIC m) # sinf and such, which MSVC has in its C library
endif()

# The features are those of the firmware's defaults, which is all of them, whatever sdkconfig says. After `scenarios` can
# follow files such as sdkconfig.minimal that turn some off
include("${REPO}/main/features.cmake")
function(add_sim target main ui_dir scenarios)
  file(GLOB_RECURSE ui_sources CONFIGURE_DEPENDS "${ui_dir}/*.c")
  mika_config_header("${CMAKE_BINARY_DIR}/config-${target}" ${ARGN})
  mika_left_out(left_out)
  list(TRANSFORM left_out REPLACE "^ui/" "${ui_dir}/")
  if(left_out)
    list(REMOVE_ITEM ui_sources ${left_out})
  endif()
  if(NOT ui_sources)
    message(STATUS "${target}: no .c files in ${ui_dir}, skipped")
    return()
  endif()
  add_executable(${target} ${main} "${scenarios}" ${ui_sources}
                 "${REPO}/components/LVGL_Driver/ScreenCapture.c")
  # main/ui is always on the path: it owns components/ui_comp.h (UI_NAME).
  target_include_directories(${target} PRIVATE "${ui_dir}" "${CMAKE_CURRENT_LIST_DIR}"
                             "${REPO}/main/ui" "${REPO}/components/LVGL_Driver" "${CMAKE_BINARY_DIR}/config-${target}")
  # As in the firmware, every file starts with it
  set(features "${REPO}/main/include/Features.h")
  target_compile_options(${target} PRIVATE "$<IF:$<C_COMPILER_ID:MSVC>,/FI${features},SHELL:-include ${features}>")
  target_link_libraries(${target} PRIVATE lvgl)
endfunction()

add_sim(ui_sim main.c "${UI_DIR}" "${TOOL}/scenarios.c")
add_sim(ui_sim_fixture main.c "${TOOL}/fixture/ui" "${TOOL}/fixture/scenarios.c")
add_sim(ui_test tests.c "${UI_DIR}" "${TOOL}/scenarios.c")

# Firmware without some features. MIKA_CONFIG can name another file than the one that turns everything off. Not with MSVC,
# whose linker also wants what the unused scenarios need
if(NOT MSVC)
  set(MIKA_CONFIG "${REPO}/sdkconfig.minimal" CACHE FILEPATH "Which features ui_features leaves out")
  add_sim(ui_features features.c "${UI_DIR}" "${TOOL}/scenarios.c" "${MIKA_CONFIG}")
  target_compile_options(ui_features PRIVATE -ffunction-sections -fdata-sections)
  target_link_options(ui_features PRIVATE -Wl,--gc-sections)
endif()
