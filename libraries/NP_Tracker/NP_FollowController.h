// SPDX-License-Identifier: GPL-3.0-or-later
/*
  NP_FollowController: turns a tracked target in the image into body-frame
  velocity commands for a multicopter in guided mode.

    yaw rate   from the horizontal angle of the target (keeps it centred)
    forward    from the target's height in the image against the wanted
               height (keeps the distance)
    vertical   optional, from the vertical angle (0 = hold altitude)

  Angles come from the camera field of view, so the gains are in physical
  units (rad/s per rad, m/s per unit of relative size). Every output is
  limited and rate-limited; with no target the outputs ramp to zero (hover).
 */
#pragma once

#include <stdint.h>

class NP_FollowController {
public:
    struct Params {
        float hfov_rad = 1.05f;         // camera horizontal field of view (~60 deg)
        float vfov_rad = 0.80f;
        float yaw_gain = 1.2f;          // rad/s per rad of error
        float yaw_rate_max = 0.9f;      // rad/s
        float yaw_deadband = 0.02f;     // rad
        float target_height = 0.35f;    // wanted box height, fraction of the image
        float fwd_gain = 3.0f;          // m/s per unit of relative size error
        float fwd_max = 2.0f;           // m/s forward
        float back_max = 1.0f;          // m/s backward
        float vz_gain = 0.0f;           // m/s per rad (0: altitude hold)
        float vz_max = 0.5f;
        float accel_max = 1.5f;         // m/s^2 on vx and vz
        float yaw_accel_max = 2.0f;     // rad/s^2
    };

    struct Target {
        float cx, cy;                   // box centre, 0..1 of the image
        float h;                        // box height, 0..1 of the image
    };

    struct Command {
        float vx, vy, vz;               // m/s body frame, z down
        float yaw_rate;                 // rad/s, positive clockwise from above
    };

    NP_FollowController() = default;
    explicit NP_FollowController(const Params &p) : _p(p) {}

    // target == nullptr: lost, slow to a hover
    const Command &update(const Target *target, float dt);
    void reset() { _cmd = Command{}; }
    const Command &command() const { return _cmd; }
    Params &params() { return _p; }

private:
    static float step(float cur, float want, float max_change);

    Params _p;
    Command _cmd {};
};
