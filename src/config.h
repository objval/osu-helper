#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <string>
#include <fstream>
#include <algorithm>
#include <filesystem>
#include <Windows.h>
#include "obf.h"

namespace cfg {

    struct settings_t {
        bool  enabled = true;

        // timing
        float hit_jitter_ms = 12.f;
        float timing_bias_ms = -2.f;
        float bpm_jitter_scale = 0.002f;

        // hold durations
        float hold_center_k1 = 65.f;
        float hold_spread_k1 = 15.f;
        float hold_center_k2 = 75.f;
        float hold_spread_k2 = 14.f;
        float hold_floor = 25.f;
        float hold_ceiling = 120.f;
        float bpm_hold_scale = 0.001f;

        // error injection
        float error_chance = 0.05f;
        float error_multiplier = 2.5f;

        // release
        float release_jitter_ms = 4.f;

        // global
        int   manual_offset_ms = 0;
        int   bpm_alternate_threshold = 120;
        bool  singletap_mode = false;

        // fatigue
        float fatigue_rate = 0.0001f;
        float fatigue_max = 1.5f;

        // keys
        int   left_key = 'Z';
        int   right_key = 'X';

        // system
        int   tick_ms = 2;
        int   tick_jitter_ms = 1;
    };

    inline std::string trim(std::string s) {
        while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\n' || s.back() == '\t'))
            s.pop_back();
        size_t i = 0;
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
        return s.substr(i);
    }

    inline settings_t parse(const std::wstring& path) {
        settings_t s{};
        std::ifstream f(path);
        if (!f) return s;
        std::string line;
        while (std::getline(f, line)) {
            if (line.empty() || line[0] == '#' || line[0] == ';') continue;
            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            auto key = trim(line.substr(0, eq));
            auto val = trim(line.substr(eq + 1));
            try {
                if (key == "enabled")             s.enabled = (val == "1" || val == "true");
                else if (key == "hit_jitter_ms")  s.hit_jitter_ms = std::stof(val);
                else if (key == "timing_bias_ms") s.timing_bias_ms = std::stof(val);
                else if (key == "bpm_jitter_scale") s.bpm_jitter_scale = std::stof(val);
                else if (key == "hold_center_k1") s.hold_center_k1 = std::stof(val);
                else if (key == "hold_spread_k1") s.hold_spread_k1 = std::stof(val);
                else if (key == "hold_center_k2") s.hold_center_k2 = std::stof(val);
                else if (key == "hold_spread_k2") s.hold_spread_k2 = std::stof(val);
                else if (key == "hold_floor")     s.hold_floor = std::stof(val);
                else if (key == "hold_ceiling")   s.hold_ceiling = std::stof(val);
                else if (key == "bpm_hold_scale") s.bpm_hold_scale = std::stof(val);
                else if (key == "error_chance")   s.error_chance = std::stof(val);
                else if (key == "error_multiplier") s.error_multiplier = std::stof(val);
                else if (key == "release_jitter_ms") s.release_jitter_ms = std::stof(val);
                else if (key == "manual_offset_ms") s.manual_offset_ms = std::stoi(val);
                else if (key == "bpm_alternate_threshold") s.bpm_alternate_threshold = std::stoi(val);
                else if (key == "singletap_mode") s.singletap_mode = (val == "1" || val == "true");
                else if (key == "fatigue_rate")   s.fatigue_rate = std::stof(val);
                else if (key == "fatigue_max")    s.fatigue_max = std::stof(val);
                else if (key == "left_key")       s.left_key = std::stoi(val);
                else if (key == "right_key")      s.right_key = std::stoi(val);
                else if (key == "tick_ms")        s.tick_ms = std::stoi(val);
                else if (key == "tick_jitter_ms") s.tick_jitter_ms = std::stoi(val);
            } catch (...) {}
        }
        return s;
    }

    inline std::wstring exe_dir() {
        wchar_t buf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        return std::filesystem::path(buf).parent_path().wstring();
    }

    inline std::wstring config_path() {
        return exe_dir() + OBF_W(L"\\config.ini");
    }

    inline settings_t load() { return parse(config_path()); }

    struct reloader_t {
        settings_t current;
        std::wstring path;
        FILETIME last_write{};
        bool initialized = false;
        void init() { path = config_path(); current = parse(path); last_write = wt(); initialized = true; }
        bool poll() {
            if (!initialized) init();
            auto w = wt();
            if (w.dwLowDateTime != last_write.dwLowDateTime || w.dwHighDateTime != last_write.dwHighDateTime) {
                last_write = w; current = parse(path); return true;
            }
            return false;
        }
        FILETIME wt() {
            FILETIME w{};
            HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
            if (h != INVALID_HANDLE_VALUE) { GetFileTime(h, nullptr, nullptr, &w); CloseHandle(h); }
            return w;
        }
    };
}
