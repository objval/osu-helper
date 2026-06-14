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
        std::mt19937 rng{std::random_device{}()};
    };

    struct relax_config_t {
        bool enabled = false;
        float hit_jitter_ms = 12.f;      // ±ms timing jitter (Gaussian)
        float hold_center_k1 = 65.f;     // K1 hold duration center (ms)
        float hold_spread_k1 = 15.f;     // K1 hold duration spread
        float hold_center_k2 = 75.f;     // K2 hold duration center
        float hold_spread_k2 = 14.f;     // K2 hold duration spread
        float hold_floor = 25.f;         // min hold time
        float hold_ceiling = 120.f;      // max hold time
        int   manual_offset_ms = 0;      // global timing offset
        int   bpm_alternate_threshold = 120;  // BPM above which to always alternate
        bool  singletap_mode = false;    // force singletap
    };

    inline float bpm_from_interval(int ms) {
        return ms > 0 ? 60000.f / static_cast<float>(ms) : 9999.f;
    }

    inline void generate_hold(state_t& st, const relax_config_t& cfg,
                               float center, float spread, bool is_slider, int slider_dur,
                               int* out_hold) {
        if (is_slider && slider_dur > 0) {
            // for sliders, hold for the slider duration ± small jitter
            std::normal_distribution<float> nd(0.f, 3.f);
            *out_hold = std::clamp(slider_dur + static_cast<int>(nd(st.rng)),
                                   15, slider_dur + 20);
            return;
        }

        // Gaussian with slight skew for circles
        std::normal_distribution<float> nd(0.f, 1.f);
        float z = nd(st.rng);
        float skew = 0.3f;
        float shaped = z + skew * (z * z - 1.f);

        std::uniform_real_distribution<float> uf(-1.f, 1.f);
        float hold = center + shaped * spread + uf(st.rng) * 2.f;
        *out_hold = static_cast<int>(std::clamp(hold, cfg.hold_floor, cfg.hold_ceiling));
    }

    inline void schedule(state_t& st, const relax_config_t& cfg,
                         const bm::beatmap_t& map) {
        for (int i = st.scheduled_through + 1; i < static_cast<int>(map.objects.size()); ++i) {
            const auto& obj = map.objects[i];

            // timing jitter
            std::normal_distribution<float> jit_nd(0.f, cfg.hit_jitter_ms);
            int jitter = static_cast<int>(jit_nd(st.rng));
            int press_ms = obj.start_ms + jitter + cfg.manual_offset_ms;

            // determine hold duration
            bool is_slider = (obj.type & bm::slider) && obj.end_ms > obj.start_ms + 150;
            int slider_dur = is_slider ? (obj.end_ms - obj.start_ms) : 0;
            int hold = 0;

            if (st.use_k2_next)
                generate_hold(st, cfg, cfg.hold_center_k2, cfg.hold_spread_k2,
                              is_slider, slider_dur, &hold);
            else
                generate_hold(st, cfg, cfg.hold_center_k1, cfg.hold_spread_k1,
                              is_slider, slider_dur, &hold);

            int release_ms = press_ms + hold;

            // choose key
            // alternation logic: always alternate if singletap_mode is off
            // or if BPM is above threshold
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
        // release keys that are due
        for (auto& c : st.queue) {
            if (c.pressed && !c.released && game_time >= c.release_ms) {
                bool& ref = (c.key == st.k1) ? st.k1_down : st.k2_down;
                release_key(c.key, ref);
                c.released = true;
            }
        }

        // press keys that are due
        for (auto& c : st.queue) {
            if (!c.pressed && game_time >= c.press_ms) {
                // release the other key first if it's still down
                if (c.key == st.k1 && st.k2_down) release_key(st.k2, st.k2_down);
                if (c.key == st.k2 && st.k1_down) release_key(st.k1, st.k1_down);

                bool& ref = (c.key == st.k1) ? st.k1_down : st.k2_down;
                press_key(c.key, ref);
                c.pressed = true;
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
