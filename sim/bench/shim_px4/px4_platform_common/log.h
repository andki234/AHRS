// SPDX-License-Identifier: GPL-3.0-or-later
// Shim for the PC build of the PX4 estimator: no log output.
#pragma once
#define PX4_DEBUG(...) do {} while (0)
#define PX4_INFO(...) do {} while (0)
#define PX4_WARN(...) do {} while (0)
#define PX4_ERR(...) do {} while (0)
