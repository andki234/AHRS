// SPDX-License-Identifier: GPL-3.0-or-later
// Shim for the PC build of the PX4 estimator: what the uORB generator makes of EstimatorAidSource2d.msg.
#pragma once
#include <stdint.h>
struct estimator_aid_source2d_s {
    uint64_t timestamp, timestamp_sample, time_last_fuse;
    double observation[2];
    float observation_variance[2], innovation[2], innovation_filtered[2], innovation_variance[2];
    float test_ratio[2], test_ratio_filtered[2];
    uint32_t device_id;
    uint8_t estimator_instance;
    bool innovation_rejected, fused;
};
