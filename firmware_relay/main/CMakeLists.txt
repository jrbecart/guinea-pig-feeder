idf_component_register(
    SRCS
        "main.c"
        "wifi_init.c"
        "relay_control.c"
        "scheduler.c"
        "rainmaker_setup.c"
        "espnow_comm.c"
    INCLUDE_DIRS "." "${CMAKE_CURRENT_SOURCE_DIR}/../.."
    PRIV_REQUIRES
        nvs_flash
        esp_wifi
        esp_netif
        esp_event
        esp_timer
        esp_driver_gpio
        espnow_protocol
)
