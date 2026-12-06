// SPDX-License-Identifier: GPL-3.0-or-later
/*
  NP_Tracker: multi-object tracker for detector output (SORT style).

  Each track runs a constant-velocity Kalman filter on its box centre and a
  smoothed size; detections are matched to the predicted boxes greedily by
  IoU (best pairs first); what is left is matched on centre distance, so a
  target that moves more than its own size between frames is kept. A track is confirmed after `min_hits` matches and
  dropped after `max_age` frames without one. Track ids never repeat, so an
  application can lock on to one object and keep it while others come and go.

      NP_Tracker tracker;
      tracker.update(detections, n, dt);           // every frame
      for (const NP_Tracker::Track &t : tracker)   // confirmed tracks
 */
#pragma once

#include <NP_Common/NP_Common.h>
#include <stdint.h>

#ifndef NP_TRACKER_MAX_TRACKS
#define NP_TRACKER_MAX_TRACKS 16
#endif

class NP_Tracker {
public:
    struct Box {
        float x, y, w, h;           // top-left corner and size, any unit (pixels)
        uint16_t cls;
        float score;
    };

    struct Track {
        uint32_t id;                // 0: free slot
        uint16_t cls;
        float score;
        float cx, cy, w, h;         // filtered box (centre, size)
        float vx, vy;               // centre velocity, units per second
        uint16_t hits;              // matched detections in total
        uint16_t misses;            // frames since the last match
        bool confirmed;

        Box box() const { return Box{cx - w * 0.5f, cy - h * 0.5f, w, h, cls, score}; }
    private:
        friend class NP_Tracker;
        float P[4][4];              // covariance of (cx, vx) and (cy, vy): [cx,vx] [cy,vy] blocks
    };

    struct Params {
        float iou_min = 0.2f;       // weakest overlap that still matches
        float dist_gate = 1.5f;     // second pass for fast motion / low frame rate: centre
                                    // distance up to this many box sizes (0: IoU only)
        uint16_t min_hits = 3;
        uint16_t max_age = 15;
        float q_pos = 4.0f;         // process noise (units^2 / s^3, white acceleration)
        float r_pos = 9.0f;         // measurement noise of the centre (units^2)
        float size_alpha = 0.4f;    // size smoothing, 0..1 (1 = no smoothing)
    };

    NP_Tracker() = default;
    explicit NP_Tracker(const Params &p) : _p(p) {}

    // one frame: predict all tracks by dt seconds, match, update, create, drop
    void update(const Box *dets, uint16_t n, float dt);
    void reset();

    const Track *find(uint32_t id) const;
    uint16_t count_confirmed() const;

    // iterate confirmed tracks
    class Iter {
    public:
        Iter(const NP_Tracker *t, uint16_t i) : _t(t), _i(i) { skip(); }
        const Track &operator*() const { return _t->_tracks[_i]; }
        Iter &operator++() { _i++; skip(); return *this; }
        bool operator!=(const Iter &o) const { return _i != o._i; }
    private:
        void skip() { while (_i < NP_TRACKER_MAX_TRACKS && !(_t->_tracks[_i].id && _t->_tracks[_i].confirmed)) { _i++; } }
        const NP_Tracker *_t;
        uint16_t _i;
    };
    Iter begin() const { return Iter(this, 0); }
    Iter end() const { return Iter(this, NP_TRACKER_MAX_TRACKS); }

    static float iou(const Box &a, const Box &b);

private:
    void predict(Track &t, float dt) const;
    void correct(Track &t, const Box &d) const;

    Params _p;
    Track _tracks[NP_TRACKER_MAX_TRACKS] {};
    uint32_t _next_id = 1;
};
