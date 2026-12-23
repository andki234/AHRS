idf_component_register(SRCS "test_main.c" PRIV_REQUIRES nav_core link esp_timer)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
