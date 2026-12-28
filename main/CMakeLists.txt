file(GLOB MAIN_SOURCES "${CMAKE_CURRENT_LIST_DIR}/impl/*.cpp")
list(APPEND MAIN_SOURCES "${CMAKE_CURRENT_LIST_DIR}/main.cpp")

# LVGL UI sources
file(GLOB_RECURSE UI_SOURCES "${CMAKE_CURRENT_LIST_DIR}/ui/*.c")
list(APPEND MAIN_SOURCES ${UI_SOURCES})

idf_component_register(SRCS ${MAIN_SOURCES}
                    INCLUDE_DIRS "include" "ui"
		    REQUIRES Audio_PCM5101 BAT_Driver BluetoothLink Display_ST77916 esp_lcd_st77916 ESP32-audioI2S I2C_Driver lvgl LVGL_Driver RTC_PCF85063 SD_Card TCA9554PWR Touch_CST816 joltwallet__littlefs
            esp_wifi esp_event esp_netif esp_http_client esp_driver_uart esp_driver_usb_serial_jtag nvs_flash fatfs esp_http_server lwip mbedtls
                    EMBED_TXTFILES "upload/upload.html" "setup/setup.html")
