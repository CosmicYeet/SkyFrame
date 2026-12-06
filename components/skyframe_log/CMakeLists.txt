idf_component_register(SRCS "skyframe_log.c" "skyframe_ramwatch.c" INCLUDE_DIRS "include"
                       REQUIRES skyframe_engine esp_system esp_hw_support heap log freertos)
