set(cases "../../cases")
idf_component_register(SRCS "test_main.c" "${cases}/test_cases.c" "${cases}/test_att.c" "${cases}/test_link.c"
                            "${cases}/test_calib.c" "${cases}/test_monitor.c" "${cases}/test_heading.c"
                       PRIV_INCLUDE_DIRS "${cases}"
                       PRIV_REQUIRES nav_core link calib)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
