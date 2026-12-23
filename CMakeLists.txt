# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

#list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/components/esp-adf/components")
add_definitions(-DLV_CONF_INCLUDE_SIMPLE=1)
include_directories("${CMAKE_CURRENT_LIST_DIR}/main")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(mika-idf)

# The project is built without optimisation, which makes drawing and sending to the display too slow for smooth animations
foreach(component lvgl__lvgl LVGL_Driver Display_ST77916 espressif__esp_lcd_st77916 esp_lcd esp_driver_spi hal)
    idf_component_get_property(library ${component} COMPONENT_LIB)
    target_compile_options(${library} PRIVATE -O2)
endforeach()

