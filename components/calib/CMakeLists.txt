idf_component_register(SRCS "calib.c" "calib_store.c" INCLUDE_DIRS "include" PRIV_REQUIRES nvs_flash)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
