idf_component_register(SRCS "att.c" "ahrs_view.c" "imu_monitor.c" "engine_baseline.c" "engine_robust.c"
                            "engine_eskf.c" "engine_eskf_filter.c" "engine_eskf_align.c"
                            "engine_eskf_gnss.c" "engine_eskf_mag.c"
                       INCLUDE_DIRS "include")
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror -Wdouble-promotion)
