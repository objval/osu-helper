#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "beatmap.h"
#include "dbg.h"
#include <Windows.h>
#include <vector>
#include <algorithm>
#include <random>
#include <cstdint>
#include <cmath>

namespace relax {

    struct scheduled_t {
        int press_ms = 0;
        int release_ms = 0;
        WORD key = 0;
        bool pressed = false;
        bool released = false;
    };

    struct state_t {
        std::vector<scheduled_t> queue;
        int scheduled_through = -1;
        int last_press_ms = -99999;
        bool k1_down = false;
        bool k2_down = false;
        bool use_k2_next = false;
        bool synced = false;
        int last_game_time = 0;
        WORD k1 = 'Z';
        WORD k2 = 'X';
        int64_t play_start_qpc = 0;   // for fatigue simulation
        int notes_hit = 0;            // counter for error injection
        std::mt19937 rng{std::random_device{}()};
    };

    struct relax_config_t {
        bool  enabled = false;

        // timing
        float hit_jitter_ms = 12.f;       // base timing jitter (±ms, Gaussian)
        float timing_bias_ms = -2.f;      // negative = early bias (human players hit early)
        float bpm_jitter_scale = 0.002f;  // how much BPM increases jitter (0.002 = +0.2ms per BPM)

        // hold durations
        float hold_center_k1 = 65.f;
        float hold_spread_k1 = 15.f;
        float hold_center_k2 = 75.f;
        float hold_spread_k2 = 14.f;
        float hold_floor = 25.f;
        float hold_ceiling = 120.f;
        float bpm_hold_scale = 0.001f;    // how much BPM shortens holds

        // error injection (makes it look human)
        float error_chance = 0.05f;       // 5% chance of a "bad hit"
        float error_multiplier = 2.5f;    // how much worse the bad hit is

        // release timing
        float release_jitter_ms = 4.f;    // ±ms jitter on key release too

        // global
        int   manual_offset_ms = 0;
        int   bpm_alternate_threshold = 120;
        bool  singletap_mode = false;

        // fatigue (subtle degradation over time)
        float fatigue_rate = 0.0001f;     // jitter increase per second of play
        float fatigue_max = 1.5f;         // max fatigue multiplier
    };

    inline float bpm_from_interval(int ms) {
        return ms > 0 ? 60000.f / static_cast<float>(ms) : 9999.f;
    }

    // high-precision timing
    inline int64_t qpc_now() {
        LARGE_INTEGER li; QueryPerformanceCounter(&li); return li.QuadPart;
    }
    inline float elapsed_sec(int64_t start) {
        static LARGE_INTEGER f = []{ LARGE_INTEGER v; QueryPerformanceFrequency(&v); return v; }();
        return static_cast<float>(qpc_now() - start) / static_cast<float>(f.QuadPart);
    }

    // generate human-like hold duration
    // accounts for BPM, key differences, and randomness
    inline int generate_hold(state_t& st, const relax_config_t& cfg,
                              float center, float spread, float bpm,
                              bool is_slider, int slider_dur) {
        if (is_slider && slider_dur > 0) {
            // sliders: hold for slider duration ± small jitter
            std::normal_distribution<float> nd(0.f, 3.f);
            return std::clamp(slider_dur + static_cast<int>(nd(st.rng)), 15, slider_dur + 20);
        }

        // BPM scaling: faster BPM = shorter holds
        float bpm_factor = 1.f - (bpm - 120.f) * cfg.bpm_hold_scale;
        bpm_factor = std::clamp(bpm_factor, 0.6f, 1.2f);
        center *= bpm_factor;

        // Gaussian with skew (human hold distribution has a right tail)
        std::normal_distribution<float> nd(0.f, 1.f);
        float z = nd(st.rng);
        float skew = 0.3f;
        float shaped = z + skew * (z * z - 1.f);

        // add small uniform noise
        std::uniform_real_distribution<float> uf(-1.f, 1.f);
        float hold = center + shaped * spread + uf(st.rng) * 2.f;

        return static_cast<int>(std::clamp(hold, cfg.hold_floor, cfg.hold_ceiling));
    }

    // generate human-like timing jitter
    // accounts for BPM, fatigue, and occasional errors
    inline int generate_jitter(state_t& st, const relax_config_t& cfg, float bpm) {
        float jitter = cfg.hit_jitter_ms;

        // BPM scaling: faster BPM = slightly more jitter
        jitter += (bpm - 120.f) * cfg.bpm_jitter_scale;
        jitter = std::max(jitter, 5.f);

        // fatigue: jitter increases over time
        if (st.play_start_qpc > 0) {
            float sec = elapsed_sec(st.play_start_qpc);
            float fatigue = 1.f + sec * cfg.fatigue_rate;
            fatigue = std::min(fatigue, cfg.fatigue_max);
            jitter *= fatigue;
        }

        // Gaussian distribution
        std::normal_distribution<float> nd(cfg.timing_bias_ms, jitter);
        float raw = nd(st.rng);

        // occasional "bad hit" (wider distribution)
        std::uniform_real_distribution<float> uf(0.f, 1.f);
        if (uf(st.rng) < cfg.error_chance) {
            raw *= cfg.error_multiplier;
        }

        return static_cast<int>(std::clamp(raw, -50.f, 50.f));
    }

    inline void schedule(state_t& st, const relax_config_t& cfg,
                         const bm::beatmap_t& map) {
        for (int i = st.scheduled_through + 1; i < static_cast<int>(map.objects.size()); ++i) {
            const auto& obj = map.objects[i];

            // calculate BPM at this object
            float bpm = 120.f; // default
            if (i > 0) {
                int gap = obj.start_ms - map.objects[i-1].start_ms;
                bpm = bpm_from_interval(gap);
            }

            // timing jitter (human-like)
            int jitter = generate_jitter(st, cfg, bpm);
            int press_ms = obj.start_ms + jitter + cfg.manual_offset_ms;

            // determine hold duration
            bool is_slider = (obj.type & bm::slider) && obj.end_ms > obj.start_ms + 150;
            int slider_dur = is_slider ? (obj.end_ms - obj.start_ms) : 0;

            float center = st.use_k2_next ? cfg.hold_center_k2 : cfg.hold_center_k1;
            float spread = st.use_k2_next ? cfg.hold_spread_k2 : cfg.hold_spread_k1;
            int hold = generate_hold(st, cfg, center, spread, bpm, is_slider, slider_dur);

            // release timing jitter
            std::normal_distribution<float> rjit(0.f, cfg.release_jitter_ms);
            int release_ms = press_ms + hold + static_cast<int>(rjit(st.rng));

            // alternation logic
            bool should_alternate = !cfg.singletap_mode;
            if (cfg.singletap_mode) {
                int gap = press_ms - st.last_press_ms;
                if (bpm_from_interval(gap) >= static_cast<float>(cfg.bpm_alternate_threshold))
                    should_alternate = true;
            }

            if (should_alternate)
                st.use_k2_next = !st.use_k2_next;

            WORD chosen = st.use_k2_next ? st.k2 : st.k1;
            if (!chosen) { st.scheduled_through = i; continue; }

            st.queue.push_back({ press_ms, release_ms, chosen, false, false });
            st.last_press_ms = press_ms;
            st.scheduled_through = i;
        }
    }

    inline void press_key(WORD vk, bool& down) {
        if (!vk || down) return;
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = vk;
        in.ki.wScan = static_cast<WORD>(MapVirtualKeyA(vk, 0));
        in.ki.dwFlags = (in.ki.wScan > 0) ? KEYEVENTF_SCANCODE : 0;
        in.ki.dwExtraInfo = 0;
        SendInput(1, &in, sizeof(INPUT));
        down = true;
    }

    inline void release_key(WORD vk, bool& down) {
        if (!vk || !down) return;
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = vk;
        in.ki.wScan = static_cast<WORD>(MapVirtualKeyA(vk, 0));
        in.ki.dwFlags = KEYEVENTF_KEYUP | ((in.ki.wScan > 0) ? KEYEVENTF_SCANCODE : 0);
        in.ki.dwExtraInfo = 0;
        SendInput(1, &in, sizeof(INPUT));
        down = false;
    }

    inline void release_all(state_t& st) {
        release_key(st.k1, st.k1_down);
        release_key(st.k2, st.k2_down);
    }

    inline void flush(state_t& st, int game_time) {
        // release first (prevents double-key state)
        for (auto& c : st.queue) {
            if (c.pressed && !c.released && game_time >= c.release_ms) {
                bool& ref = (c.key == st.k1) ? st.k1_down : st.k2_down;
                release_key(c.key, ref);
                c.released = true;
            }
        }

        // then press
        for (auto& c : st.queue) {
            if (!c.pressed && game_time >= c.press_ms) {
                // ensure other key is released first
                if (c.key == st.k1 && st.k2_down) release_key(st.k2, st.k2_down);
                if (c.key == st.k2 && st.k1_down) release_key(st.k1, st.k1_down);

                bool& ref = (c.key == st.k1) ? st.k1_down : st.k2_down;
                press_key(c.key, ref);
                c.pressed = true;
                st.notes_hit++;
            }
        }

        // purge completed
        st.queue.erase(
            std::remove_if(st.queue.begin(), st.queue.end(),
                [](const scheduled_t& c) { return c.released; }),
            st.queue.end());
    }

    inline void reset(state_t& st) {
        release_all(st);
        st.queue.clear();
        st.scheduled_through = -1;
        st.last_press_ms = -99999;
        st.use_k2_next = false;
        st.synced = false;
        st.last_game_time = 0;
        st.play_start_qpc = qpc_now();
        st.notes_hit = 0;
    }

    inline void update(state_t& st, const relax_config_t& cfg,
                       int32_t game_time, bool in_play, const bm::beatmap_t& map,
                       WORD left_key, WORD right_key) {
        st.k1 = left_key ? left_key : 'Z';
        st.k2 = right_key ? right_key : 'X';

        if (!cfg.enabled || !in_play || !map.loaded || map.objects.empty()) {
            if (st.synced) reset(st);
            return;
        }

        // sync on play start or game time rewind
        if (!st.synced || game_time < st.last_game_time - 200) {
            reset(st);
            st.synced = true;
            schedule(st, cfg, map);
            dbg::log("[RX] synced: " + std::to_string(st.queue.size()) + " objects scheduled");
        }
        st.last_game_time = game_time;

        // purge stale (missed by >50ms)
        st.queue.erase(
            std::remove_if(st.queue.begin(), st.queue.end(),
                [game_time](const scheduled_t& c) {
                    return !c.pressed && c.press_ms < game_time - 50;
                }),
            st.queue.end());

        flush(st, game_time);
    }
}
