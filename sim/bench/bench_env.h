// SPDX-License-Identifier: GPL-3.0-or-later
// Parameters of the bench engines. With -DBENCH_TUNE an environment variable of the same name overrides
// them, for tuning on development seeds. Normal builds use the values in the source.
#pragma once
#include <stdlib.h>

static inline double tune(const char *name, double value)
{
#ifdef BENCH_TUNE
    const char *v = getenv(name);
    return v ? atof(v) : value;
#else
    (void)name;
    return value;
#endif
}
