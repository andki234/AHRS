set(cases "../../cases")
idf_component_register(SRCS "test_main.c" "${cases}/test_cases.c" "${cases}/test_att.c" "${cases}/test_link.c"
                            "${cases}/test_calib.c" "${cases}/test_monitor.c" "${cases}/test_heading.c"
                            "${cases}/test_ubx.c" "../../../components/gnss_ubx/ubx.c"
                       PRIV_INCLUDE_DIRS "${cases}" "../../../components/gnss_ubx/include"
                       PRIV_REQUIRES nav_core link calib)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
