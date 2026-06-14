#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <cmath>
#include <algorithm>
#include <random>
#include <cstdint>
#include "../src/dbg.h"

namespace human {

    struct point_t { float x, y; };

    struct move_state_t {
        bool active = false;
        point_t target{};
        point_t current{};
        float elapsed_ms = 0.f;
        float duration_ms = 0.f;
        bool arrived = false;
        std::mt19937* rng = nullptr;
    };

    // simple direct movement — interpolate from current to target
    inline void start_move(move_state_t& st, int from_x, int from_y,
                           int to_x, int to_y, std::mt19937& rng) {
        st.current = { static_cast<float>(from_x), static_cast<float>(from_y) };
        st.target = { static_cast<float>(to_x), static_cast<float>(to_y) };

        float dx = st.target.x - st.current.x;
        float dy = st.target.y - st.current.y;
        float dist = std::sqrt(dx * dx + dy * dy);

        // duration based on distance
        st.duration_ms = std::clamp(dist * 1.5f, 20.f, 150.f);
        st.elapsed_ms = 0.f;
        st.active = true;
        st.arrived = false;
        st.rng = &rng;

        dbg::log("[MOVE] start: from=(" + std::to_string(from_x) + "," + std::to_string(from_y) +
                 ") to=(" + std::to_string(to_x) + "," + std::to_string(to_y) +
                 ") dur=" + std::to_string(static_cast<int>(st.duration_ms)) + "ms");
    }

    // update — returns true when arrived
    inline bool update(move_state_t& st) {
        if (!st.active) return true;

        st.elapsed_ms += 8.f; // tick interval
        float t = std::clamp(st.elapsed_ms / st.duration_ms, 0.f, 1.f);

        // ease-in-ease-out
        float eased = t * t * (3.f - 2.f * t);

        float x = st.current.x + (st.target.x - st.current.x) * eased;
        float y = st.current.y + (st.target.y - st.current.y) * eased;

        // add tiny jitter
        if (st.rng) {
            std::uniform_real_distribution<float> jitter(-0.5f, 0.5f);
            x += jitter(*st.rng);
            y += jitter(*st.rng);
        }

        BOOL ok = SetCursorPos(static_cast<int>(x), static_cast<int>(y));

        if (t >= 1.f) {
            SetCursorPos(static_cast<int>(st.target.x), static_cast<int>(st.target.y));
            st.active = false;
            st.arrived = true;
            dbg::log("[MOVE] arrived at (" + std::to_string(static_cast<int>(st.target.x)) +
                     "," + std::to_string(static_cast<int>(st.target.y)) + ") ok=" + std::to_string(ok));
            return true;
        }
        return false;
    }

    inline void snap(int x, int y) {
        BOOL ok = SetCursorPos(x, y);
        dbg::log("[SNAP] to (" + std::to_string(x) + "," + std::to_string(y) + ") ok=" + std::to_string(ok));
    }
}
