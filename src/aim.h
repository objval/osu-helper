#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "beatmap.h"
#include "playfield.h"
#include "config.h"
#include <Windows.h>
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <random>

namespace aim {

    struct target_t {
        float x = 0.f, y = 0.f;
        float hit_r = 0.f;
        int32_t hit_ms = 0, now_ms = 0;
        bool valid = false;
    };

    // correlated noise — Brownian motion with mean reversion
    // produces smooth tremor indistinguishable from hand movement
    // (not independent Gaussian jumps like prostit/LAME use)
    struct noise_t {
        float x = 0.f, y = 0.f;   // position
        float vx = 0.f, vy = 0.f; // velocity
    };

    struct state_t {
        float off_x = 0.f, off_y = 0.f;
        float ema_x = 0.f, ema_y = 0.f;
        float last_raw_x = 0.f, last_raw_y = 0.f;
        int64_t last_tick_qpc = 0;
        noise_t noise;
        std::mt19937 rng{std::random_device{}()};
        std::normal_distribution<float> gauss{0.f, 1.f};
    };

    inline float len2(float x, float y) { return std::sqrt(x * x + y * y); }

    inline float angle_between(float ax, float ay, float bx, float by) {
        float la = len2(ax, ay), lb = len2(bx, by);
        if (la < 1e-5f || lb < 1e-5f) return 0.f;
        return std::acos(std::clamp((ax * bx + ay * by) / (la * lb), -1.f, 1.f)) * 57.295776f;
    }

    // high-precision timing via QPC (sub-microsecond, not GetTickCount's ~15ms)
    inline int64_t qpc_now() {
        LARGE_INTEGER li;
        QueryPerformanceCounter(&li);
        return li.QuadPart;
    }
    inline int64_t qpc_freq() {
        static LARGE_INTEGER f = []{ LARGE_INTEGER v; QueryPerformanceFrequency(&v); return v; }();
        return f.QuadPart;
    }
    inline float qpc_dt_ms(int64_t prev) {
        if (!prev) return 7.5f;
        int64_t now = qpc_now();
        float dt = static_cast<float>(now - prev) * 1000.f / static_cast<float>(qpc_freq());
        return std::clamp(dt, 0.1f, 50.f);
    }

    // update correlated noise (Brownian + mean reversion + damping)
    // produces ~8-12Hz tremor that matches human hand tremor frequency
    inline void update_noise(noise_t& n, float dt_s, std::mt19937& rng,
                             std::normal_distribution<float>& gauss, float intensity) {
        if (intensity < 0.001f) {
            // decay toward zero when not active
            n.x *= 0.95f; n.y *= 0.95f;
            n.vx *= 0.9f; n.vy *= 0.9f;
            return;
        }

        float ax = gauss(rng) * intensity * 800.f;
        float ay = gauss(rng) * intensity * 800.f;

        // mean reversion — pull back toward origin
        constexpr float k_reversion = 120.f;
        ax -= n.x * k_reversion;
        ay -= n.y * k_reversion;

        // integrate velocity
        n.vx += ax * dt_s;
        n.vy += ay * dt_s;

        // damping (prevents runaway oscillation)
        constexpr float k_damp = 0.88f;
        n.vx *= k_damp;
        n.vy *= k_damp;

        // integrate position
        n.x += n.vx * dt_s;
        n.y += n.vy * dt_s;

        // hard clamp
        constexpr float k_max = 1.8f;
        n.x = std::clamp(n.x, -k_max, k_max);
        n.y = std::clamp(n.y, -k_max, k_max);
    }

    inline target_t find_target(const bm::beatmap_t& map, int32_t cur_time,
                                 const pf::rect_t& win, float cs) {
        target_t best{};
        int32_t best_tl = INT32_MAX;
        for (auto& obj : map.objects) {
            if (obj.type & bm::spinner) continue;
            if (cur_time > obj.end_ms) continue;
            int32_t tl = obj.start_ms - cur_time;
            if (tl >= best_tl) continue;
            auto pt = pf::to_screen(obj.x, obj.y, win, obj.stack);
            best.x = static_cast<float>(pt.x);
            best.y = static_cast<float>(pt.y);
            best.hit_ms = obj.start_ms;
            best.hit_r = pf::hit_radius(cs, win);
            best.valid = true;
            best_tl = tl;
        }
        best.now_ms = cur_time;
        return best;
    }

    inline bool apply(const cfg::settings_t& cfg, state_t& st,
                      const target_t& tgt, float raw_x, float raw_y,
                      float* out_dx, float* out_dy) {
        if (!out_dx || !out_dy) return false;

        // high-precision dt
        float dt_ms = qpc_dt_ms(st.last_tick_qpc);
        st.last_tick_qpc = qpc_now();
        float dt_s = dt_ms / 1000.f;
        float dt_n = std::clamp(dt_ms / 7.5f, 0.01f, 2.5f);

        // user movement
        float udx = raw_x - st.last_raw_x;
        float udy = raw_y - st.last_raw_y;
        float udist = len2(udx, udy);
        st.last_raw_x = raw_x;
        st.last_raw_y = raw_y;

        // noise intensity scales with pull strength
        float strength_n = std::clamp(cfg.strength / 12.f, 0.f, 1.f);
        float noise_intensity = strength_n * 0.15f; // subtle

        // no target -> decay
        if (!tgt.valid) {
            float decay = std::exp(-cfg.smooth_k * dt_n * 3.f);
            st.off_x *= decay; st.off_y *= decay;
            st.ema_x = st.off_x; st.ema_y = st.off_y;
            update_noise(st.noise, dt_s, st.rng, st.gauss, noise_intensity * 0.3f);
            *out_dx = st.off_x + st.noise.x;
            *out_dy = st.off_y + st.noise.y;
            return true;
        }

        // timing window
        int time_until = tgt.hit_ms - tgt.now_ms;
        bool in_window = (time_until >= 0 && time_until <= cfg.timing_ms);

        if (!in_window) {
            float decay = std::exp(-cfg.smooth_k * dt_n * 2.f);
            st.off_x *= decay; st.off_y *= decay;
            st.ema_x = st.off_x; st.ema_y = st.off_y;
            update_noise(st.noise, dt_s, st.rng, st.gauss, noise_intensity * 0.3f);
            *out_dx = st.off_x + st.noise.x;
            *out_dy = st.off_y + st.noise.y;
            return true;
        }

        // angle gate
        float to_x = tgt.x - raw_x;
        float to_y = tgt.y - raw_y;
        float ang = (udist >= cfg.dead_zone_px) ? angle_between(udx, udy, to_x, to_y) : 0.f;
        bool blocked = (udist >= cfg.dead_zone_px && ang > cfg.cone_deg);

        if (blocked) {
            float decay = std::exp(-cfg.smooth_k * dt_n * 4.f);
            st.off_x *= decay; st.off_y *= decay;
            st.ema_x = st.off_x; st.ema_y = st.off_y;
            update_noise(st.noise, dt_s, st.rng, st.gauss, noise_intensity * 0.2f);
            *out_dx = st.off_x + st.noise.x;
            *out_dy = st.off_y + st.noise.y;
            return true;
        }

        // time-blended pull
        float t = static_cast<float>(time_until) / static_cast<float>(cfg.timing_ms);
        float blend = cfg.blend_early + (cfg.blend_late - cfg.blend_early) * (1.f - t);
        float pull_mag = blend * strength_n;

        float pull_x = to_x * pull_mag;
        float pull_y = to_y * pull_mag;

        // EMA smoothing of pull signal
        float alpha = std::clamp(cfg.smooth_k * dt_n, 0.02f, 0.25f);
        st.ema_x += (pull_x - st.ema_x) * alpha;
        st.ema_y += (pull_y - st.ema_y) * alpha;

        // blend offset toward EMA
        float blend_rate = std::clamp(dt_n * 0.3f, 0.03f, 0.18f);
        st.off_x += (st.ema_x - st.off_x) * blend_rate;
        st.off_y += (st.ema_y - st.off_y) * blend_rate;

        // correlated noise (active — more tremor when pulling)
        update_noise(st.noise, dt_s, st.rng, st.gauss, noise_intensity);

        // cap per-step
        float step = len2(st.off_x, st.off_y);
        if (step > cfg.max_step_px && step > 0.001f) {
            float s = cfg.max_step_px / step;
            st.off_x *= s; st.off_y *= s;
            st.ema_x = st.off_x; st.ema_y = st.off_y;
        }

        *out_dx = st.off_x + st.noise.x;
        *out_dy = st.off_y + st.noise.y;
        return true;
    }

    inline void nudge_cursor(float dx, float dy) {
        if (std::abs(dx) < 0.35f && std::abs(dy) < 0.35f) return;
        POINT cur{};
        GetCursorPos(&cur);
        SetCursorPos(cur.x + static_cast<int>(std::lround(dx)),
                     cur.y + static_cast<int>(std::lround(dy)));
    }
}
