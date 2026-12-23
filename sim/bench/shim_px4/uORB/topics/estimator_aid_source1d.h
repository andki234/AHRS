// SPDX-License-Identifier: GPL-3.0-or-later
// Shim for the PC build of the PX4 estimator: what the uORB generator makes of EstimatorAidSource1d.msg.
#pragma once
#include <stdint.h>
struct estimator_aid_source1d_s {
    uint64_t timestamp, timestamp_sample, time_last_fuse;
    float observation;
    float observation_variance, innovation, innovation_filtered, innovation_variance;
    float test_ratio, test_ratio_filtered;
    uint32_t device_id;
    uint8_t estimator_instance;
    bool innovation_rejected, fused;
};
