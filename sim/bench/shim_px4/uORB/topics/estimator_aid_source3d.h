// SPDX-License-Identifier: GPL-3.0-or-later
// Shim for the PC build of the PX4 estimator: what the uORB generator makes of EstimatorAidSource3d.msg.
#pragma once
#include <stdint.h>
struct estimator_aid_source3d_s {
    uint64_t timestamp, timestamp_sample, time_last_fuse;
    float observation[3];
    float observation_variance[3], innovation[3], innovation_filtered[3], innovation_variance[3];
    float test_ratio[3], test_ratio_filtered[3];
    uint32_t device_id;
    uint8_t estimator_instance;
    bool innovation_rejected, fused;
};
