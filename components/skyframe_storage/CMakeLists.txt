idf_component_register(SRCS "skyframe_sd.c" "skyframe_usb_serial.c" INCLUDE_DIRS "include"
                       REQUIRES fatfs sdmmc espressif__esp_tinyusb esp_app_format skyframe_log)
