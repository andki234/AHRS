idf_component_register(SRCS "gnss_ubx.c" "ubx.c" INCLUDE_DIRS "include"
                       REQUIRES nav_core
                       PRIV_REQUIRES esp_driver_uart esp_driver_gpio esp_timer)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
