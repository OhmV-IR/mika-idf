# Firmware for the added Bluetooth chip, an original ESP32. It is separate from Mika's own firmware. See README.md
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# What both firmwares share
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../components/BluetoothLink")
# Only what this uses, so that it builds faster
idf_build_set_property(MINIMAL_BUILD ON)
project(mika-bluetooth)
