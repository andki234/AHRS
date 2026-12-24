idf_component_register(SRCS "main.c" PRIV_REQUIRES ahrs_task ble_link gnss_ubx esp_driver_i2c esp_driver_usb_serial_jtag)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
