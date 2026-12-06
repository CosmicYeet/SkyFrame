idf_component_register(SRCS "skyframe_ui.c" "sf_draw_arc.c"
                       INCLUDE_DIRS "include"
                       REQUIRES lvgl__lvgl skyframe_engine skyframe_screens)
