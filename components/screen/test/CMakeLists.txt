idf_component_register(
    SRCS "test_screen_config.c"
         "../../../main/screen/screen_config.c"
    INCLUDE_DIRS "." "../../../main/screen"
    REQUIRES unity screen json
)
