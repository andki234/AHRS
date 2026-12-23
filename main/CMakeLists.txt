idf_component_register(SRCS "main.c"
                       PRIV_REQUIRES nav_core link calib imu_lsm6dsox mag_lis3mdl esp_driver_i2c esp_driver_usb_serial_jtag esp_timer)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
