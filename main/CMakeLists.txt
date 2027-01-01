include("${CMAKE_CURRENT_LIST_DIR}/features.cmake")

file(GLOB MAIN_SOURCES RELATIVE "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_CURRENT_LIST_DIR}/impl/*.cpp")
list(APPEND MAIN_SOURCES "main.cpp")

# LVGL UI sources
file(GLOB_RECURSE UI_SOURCES RELATIVE "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_CURRENT_LIST_DIR}/ui/*.c")
list(APPEND MAIN_SOURCES ${UI_SOURCES})

# Without the features that are off. ESP-IDF reads this file twice, the first time without the options
set(PAGES "")
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    mika_left_out(LEFT_OUT)
    if(LEFT_OUT)
        list(REMOVE_ITEM MAIN_SOURCES ${LEFT_OUT})
    endif()
    if(CONFIG_MIKA_UPLOAD)
        list(APPEND PAGES "upload/upload.html")
        if(NOT CONFIG_MIKA_MUSIC AND NOT CONFIG_MIKA_RADIO AND NOT CONFIG_MIKA_CALENDAR)
            message(WARNING "The upload page is on, but has nothing to offer without music, the radio or the calendar")
        endif()
    endif()
    if(CONFIG_MIKA_PHONE_SETUP)
        list(APPEND PAGES "setup/setup.html")
    endif()
endif()

idf_component_register(SRCS ${MAIN_SOURCES}
                    INCLUDE_DIRS "include" "ui"
		    REQUIRES Audio_PCM5101 BAT_Driver BluetoothLink Display_ST77916 esp_lcd_st77916 ESP32-audioI2S I2C_Driver lvgl LVGL_Driver RTC_PCF85063 SD_Card TCA9554PWR Touch_CST816 joltwallet__littlefs
            esp_wifi esp_event esp_netif esp_http_client esp_driver_uart esp_driver_usb_serial_jtag nvs_flash fatfs esp_http_server lwip mbedtls
                    EMBED_TXTFILES ${PAGES})

# Or an #if on an option would leave its feature out in a file that forgot to include it
target_compile_options(${COMPONENT_LIB} PRIVATE
    "$<$<COMPILE_LANGUAGE:C,CXX>:SHELL:-include ${CMAKE_CURRENT_LIST_DIR}/include/Features.h>")
