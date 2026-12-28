idf_component_register(SRCS "main.cpp" "ChipLogic.cpp" "MikaSound.cpp" "PairedStore.cpp" "Radio.cpp" "Retimer.cpp"
                    INCLUDE_DIRS "."
                    REQUIRES BluetoothLink bt nvs_flash esp_driver_i2s esp_driver_uart esp_timer)
