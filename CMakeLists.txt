# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

#list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/components/esp-adf/components")
add_definitions(-DLV_CONF_INCLUDE_SIMPLE=1)
include_directories("${CMAKE_CURRENT_LIST_DIR}/main")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(mika-idf)

# The project is optimised for size. Drawing and sending to the display must be fast instead, for smooth animations
foreach(component lvgl__lvgl LVGL_Driver Display_ST77916 espressif__esp_lcd_st77916 esp_lcd esp_driver_spi hal)
    idf_component_get_property(library ${component} COMPONENT_LIB)
    target_compile_options(${library} PRIVATE -O2)
endforeach()

# Full file names from the SD card, see the header. PUBLIC, so that everything that uses FatFS gets it too
idf_component_get_property(fatfs_library fatfs COMPONENT_LIB)
target_compile_options(${fatfs_library} PUBLIC
    "$<$<COMPILE_LANGUAGE:C,CXX>:SHELL:-include ${CMAKE_CURRENT_LIST_DIR}/components/SD_Card/long_file_names.h>")

# Arduino prints its own lines for a failed I2C transfer. While the touch chip does not answer, that is many times a
# second. I2C_Driver and the drivers that use it report the failures
idf_component_get_property(arduino_library espressif__arduino-esp32 COMPONENT_LIB)
idf_component_get_property(arduino_dir espressif__arduino-esp32 COMPONENT_DIR)
set_source_files_properties("${arduino_dir}/cores/esp32/esp32-hal-i2c-ng.c" "${arduino_dir}/libraries/Wire/src/Wire.cpp"
                            TARGET_DIRECTORY ${arduino_library} PROPERTIES COMPILE_DEFINITIONS CORE_DEBUG_LEVEL=0)

# This one of our own files also draws every pixel itself
idf_component_get_property(main_library main COMPONENT_LIB)
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/main/ui/components/ui_CurvedTitle.c"
                            TARGET_DIRECTORY ${main_library} PROPERTIES COMPILE_OPTIONS -O2)
# Decoding album covers is nearly all calculating
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/main/impl/JpegDecoder.cpp"
                            "${CMAKE_CURRENT_LIST_DIR}/main/impl/PngDecoder.cpp"
                            "${CMAKE_CURRENT_LIST_DIR}/main/impl/PictureDecoder.cpp"
                            TARGET_DIRECTORY ${main_library} PROPERTIES COMPILE_OPTIONS -O2)

# And these calculate every sample of the sound
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/main/impl/AudioEngine.cpp" "${CMAKE_CURRENT_LIST_DIR}/main/impl/TestSound.cpp"
                            TARGET_DIRECTORY ${main_library} PROPERTIES COMPILE_OPTIONS -O2)

