idf_component_register(SRCS "imu_lsm6dsox.c" INCLUDE_DIRS "include" REQUIRES esp_driver_i2c)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
