idf_component_register(SRCS "ahrs_task.c" "telemetry.c" INCLUDE_DIRS "include"
                       REQUIRES esp_driver_i2c
                       PRIV_REQUIRES nav_core link ble_link calib gnss_ubx imu_lsm6dsox mag_lis3mdl
                                     esp_driver_usb_serial_jtag esp_timer)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
