idf_component_register(SRCS "att.c" "engine_baseline.c" "engine_robust.c" "engine_eskf.c" INCLUDE_DIRS "include")
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror -Wdouble-promotion)
