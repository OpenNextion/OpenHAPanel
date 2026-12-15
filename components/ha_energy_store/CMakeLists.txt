idf_component_register(
    SRCS "ha_energy_store.c"
    INCLUDE_DIRS "include"
    REQUIRES ha_ws ha_entity_store json freertos esp_timer sys_time
)
