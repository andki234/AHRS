idf_component_register(SRCS "ble_link.c" INCLUDE_DIRS "include" PRIV_REQUIRES bt)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
