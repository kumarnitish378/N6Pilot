// SPDX-License-Identifier: GPL-3.0-or-later
#include "NP_Tracker.h"

#include <math.h>
#include <string.h>

// The x and y axes are independent constant-velocity filters; their 2x2
// covariances are the diagonal blocks P[0..1][0..1] and P[2..3][2..3].

static void kf_predict(float &p, float &v, float P[4][4], int o, float dt, float q)
{
    p += v * dt;
    const float dt2 = dt * dt, dt3 = dt2 * dt;
    const float p00 = P[o][o], p01 = P[o][o + 1], p11 = P[o + 1][o + 1];
    // F P F^T + Q, F = [[1, dt], [0, 1]], Q = q [[dt^3/3, dt^2/2], [dt^2/2, dt]]
    P[o][o] = p00 + 2.0f * dt * p01 + dt2 * p11 + q * dt3 / 3.0f;
    P[o][o + 1] = P[o + 1][o] = p01 + dt * p11 + q * dt2 * 0.5f;
    P[o + 1][o + 1] = p11 + q * dt;
}

static void kf_correct(float &p, float &v, float P[4][4], int o, float z, float r)
{
    const float s = P[o][o] + r;
    const float k0 = P[o][o] / s, k1 = P[o + 1][o] / s;
    const float y = z - p;
    p += k0 * y;
    v += k1 * y;
    const float p00 = P[o][o], p01 = P[o][o + 1], p11 = P[o + 1][o + 1];
    P[o][o] = (1.0f - k0) * p00;
    P[o][o + 1] = P[o + 1][o] = (1.0f - k0) * p01;
    P[o + 1][o + 1] = p11 - k1 * p01;
}

float NP_Tracker::iou(const Box &a, const Box &b)
{
    const float x0 = a.x > b.x ? a.x : b.x;
    const float y0 = a.y > b.y ? a.y : b.y;
    const float x1 = (a.x + a.w) < (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
    const float y1 = (a.y + a.h) < (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
    if (x1 <= x0 || y1 <= y0) {
        return 0.0f;
    }
    const float inter = (x1 - x0) * (y1 - y0);
    const float uni = a.w * a.h + b.w * b.h - inter;
    return uni > 0.0f ? inter / uni : 0.0f;
}

void NP_Tracker::reset()
{
    memset(_tracks, 0, sizeof(_tracks));
}

void NP_Tracker::predict(Track &t, float dt) const
{
    kf_predict(t.cx, t.vx, t.P, 0, dt, _p.q_pos);
    kf_predict(t.cy, t.vy, t.P, 2, dt, _p.q_pos);
}

void NP_Tracker::correct(Track &t, const Box &d) const
{
    kf_correct(t.cx, t.vx, t.P, 0, d.x + d.w * 0.5f, _p.r_pos);
    kf_correct(t.cy, t.vy, t.P, 2, d.y + d.h * 0.5f, _p.r_pos);
    t.w += _p.size_alpha * (d.w - t.w);
    t.h += _p.size_alpha * (d.h - t.h);
    t.score = d.score;
    t.cls = d.cls;
    t.hits++;
    t.misses = 0;
    if (t.hits >= _p.min_hits) {
        t.confirmed = true;
    }
}

void NP_Tracker::update(const Box *dets, uint16_t n, float dt)
{
    if (dt < 0.0f) {
        dt = 0.0f;
    }
    if (n > 64) {
        n = 64;
    }
    for (Track &t : _tracks) {
        if (t.id != 0) {
            predict(t, dt);
        }
    }

    // greedy association: repeatedly take the best remaining (track, detection) pair
    bool det_used[64] = {};
    bool trk_used[NP_TRACKER_MAX_TRACKS] = {};
    for (;;) {
        float best = _p.iou_min;
        int bt = -1, bd = -1;
        for (int i = 0; i < NP_TRACKER_MAX_TRACKS; i++) {
            if (_tracks[i].id == 0 || trk_used[i]) {
                continue;
            }
            const Box tb = _tracks[i].box();
            for (int j = 0; j < n; j++) {
                if (det_used[j] || dets[j].cls != _tracks[i].cls) {
                    continue;
                }
                const float v = iou(tb, dets[j]);
                if (v > best) {
                    best = v;
                    bt = i;
                    bd = j;
                }
            }
        }
        if (bt < 0) {
            break;
        }
        trk_used[bt] = det_used[bd] = true;
        correct(_tracks[bt], dets[bd]);
    }

    // second pass: nearest centres, gated by the track's size
    while (_p.dist_gate > 0.0f) {
        float best = _p.dist_gate;
        int bt = -1, bd = -1;
        for (int i = 0; i < NP_TRACKER_MAX_TRACKS; i++) {
            const Track &t = _tracks[i];
            if (t.id == 0 || trk_used[i]) {
                continue;
            }
            const float size = t.w > t.h ? t.w : t.h;
            if (size <= 0.0f) {
                continue;
            }
            for (int j = 0; j < n; j++) {
                if (det_used[j] || dets[j].cls != t.cls) {
                    continue;
                }
                const float dx = dets[j].x + dets[j].w * 0.5f - t.cx;
                const float dy = dets[j].y + dets[j].h * 0.5f - t.cy;
                const float d = sqrtf(dx * dx + dy * dy) / size;
                if (d < best) {
                    best = d;
                    bt = i;
                    bd = j;
                }
            }
        }
        if (bt < 0) {
            break;
        }
        trk_used[bt] = det_used[bd] = true;
        correct(_tracks[bt], dets[bd]);
    }

    // unmatched tracks age; unconfirmed ones go at the first miss
    for (int i = 0; i < NP_TRACKER_MAX_TRACKS; i++) {
        Track &t = _tracks[i];
        if (t.id == 0 || trk_used[i]) {
            continue;
        }
        t.misses++;
        if (t.misses > _p.max_age || !t.confirmed) {
            t.id = 0;
        }
    }

    // unmatched detections start tracks
    for (int j = 0; j < n; j++) {
        if (det_used[j]) {
            continue;
        }
        for (Track &t : _tracks) {
            if (t.id != 0) {
                continue;
            }
            memset(&t, 0, sizeof(t));
            t.id = _next_id++;
            if (_next_id == 0) {
                _next_id = 1;
            }
            t.cls = dets[j].cls;
            t.score = dets[j].score;
            t.cx = dets[j].x + dets[j].w * 0.5f;
            t.cy = dets[j].y + dets[j].h * 0.5f;
            t.w = dets[j].w;
            t.h = dets[j].h;
            t.P[0][0] = t.P[2][2] = _p.r_pos;
            t.P[1][1] = t.P[3][3] = 100.0f * _p.r_pos;     // unknown velocity
            t.hits = 1;
            t.confirmed = _p.min_hits <= 1;
            break;
        }
    }
}

const NP_Tracker::Track *NP_Tracker::find(uint32_t id) const
{
    if (id == 0) {
        return nullptr;
    }
    for (const Track &t : _tracks) {
        if (t.id == id) {
            return &t;
        }
    }
    return nullptr;
}

uint16_t NP_Tracker::count_confirmed() const
{
    uint16_t c = 0;
    for (const Track &t : *this) {
        (void)t;
        c++;
    }
    return c;
}
