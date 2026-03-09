idf_component_register(SRCS "main.c"
                       PRIV_REQUIRES esp_adc esp_driver_uart esp_driver_gpio driver
                       INCLUDE_DIRS ".")
