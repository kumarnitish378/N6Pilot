// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_FollowController.h"

#include <math.h>

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

float NP_FollowController::step(float cur, float want, float max_change)
{
    return cur + clampf(want - cur, -max_change, max_change);
}

const NP_FollowController::Command &NP_FollowController::update(const Target *t, float dt)
{
    dt = clampf(dt, 0.0f, 0.5f);
    float yaw = 0.0f, vx = 0.0f, vz = 0.0f;
    if (t != nullptr) {
        // pinhole: angle = atan((u - 0.5) * 2 tan(fov / 2))
        const float ax = atanf((t->cx - 0.5f) * 2.0f * tanf(_p.hfov_rad * 0.5f));
        const float ay = atanf((t->cy - 0.5f) * 2.0f * tanf(_p.vfov_rad * 0.5f));
        if (fabsf(ax) > _p.yaw_deadband) {
            yaw = clampf(_p.yaw_gain * ax, -_p.yaw_rate_max, _p.yaw_rate_max);
        }
        // size error relative to the wanted size: >0 too far, <0 too close.
        // Only drive forward when roughly facing the target.
        if (t->h > 0.0f) {
            const float e = (_p.target_height - t->h) / _p.target_height;
            const float facing = clampf(1.0f - fabsf(ax) / (_p.hfov_rad * 0.5f), 0.0f, 1.0f);
            vx = clampf(_p.fwd_gain * e * facing, -_p.back_max, _p.fwd_max);
        }
        vz = clampf(_p.vz_gain * ay, -_p.vz_max, _p.vz_max);
    }
    _cmd.vx = step(_cmd.vx, vx, _p.accel_max * dt);
    _cmd.vz = step(_cmd.vz, vz, _p.accel_max * dt);
    _cmd.yaw_rate = step(_cmd.yaw_rate, yaw, _p.yaw_accel_max * dt);
    _cmd.vy = 0.0f;
    return _cmd;
}
