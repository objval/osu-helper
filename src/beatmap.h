#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <Windows.h>

namespace bm {

    enum obj_type : uint8_t {
        circle  = 1,
        slider  = 2,
        spinner = 8
    };

    struct hit_obj {
        int32_t start_ms = 0;
        int32_t end_ms   = 0;
        float   x = 0.f;
        float   y = 0.f;
        uint8_t type = 0;
        int32_t stack  = 0;
        std::string curve;      // slider curve string (e.g. "B|256:192|300:200")
        float   slider_len = 0.f;
        int32_t slider_rep  = 0;
    };

    struct timing_pt {
        int32_t offset = 0;
        float   beat_len = 500.f;
        bool    uninherited = true;
    };

    struct beatmap_t {
        float cs = 5.f;
        std::vector<hit_obj> objects;
        bool loaded = false;
        std::string path;
    };

    // ---- helpers ----

    inline std::string trim(std::string s) {
        while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\n'))
            s.pop_back();
        size_t i = 0;
        while (i < s.size() && s[i] == ' ') ++i;
        return s.substr(i);
    }

    inline std::vector<std::string> split_csv(const std::string& line) {
        std::vector<std::string> parts;
        std::stringstream ss(line);
        std::string item;
        while (std::getline(ss, item, ','))
            parts.push_back(trim(item));
        return parts;
    }

    inline float beat_len_at(const std::vector<timing_pt>& tps, int32_t time) {
        float last_uninherited = 500.f;
        float current = 500.f;
        for (auto& tp : tps) {
            if (tp.offset > time) break;
            if (tp.uninherited) {
                last_uninherited = tp.beat_len;
                current = tp.beat_len;
            } else if (tp.beat_len < 0.f) {
                current = last_uninherited * (tp.beat_len / -100.f);
            }
        }
        if (current <= 0.f || std::isnan(current) || std::isinf(current))
            return 500.f;
        return current;
    }

    // stacking: objects at the same position get an offset index
    inline void apply_stacking(std::vector<hit_obj>& objs) {
        int32_t last_x = -1, last_y = -1, last_stack = 0;
        for (auto& o : objs) {
            int32_t ix = static_cast<int32_t>(o.x);
            int32_t iy = static_cast<int32_t>(o.y);
            if (ix == last_x && iy == last_y) {
                o.stack = last_stack + 1;
            } else {
                o.stack = 0;
            }
            last_x = ix;
            last_y = iy;
            last_stack = o.stack;
        }
    }

    // parse a .osu file
    inline bool parse(const std::wstring& path, beatmap_t& out) {
        std::ifstream f(path);
        if (!f) return false;

        out = {};
        // convert wstring path to utf8
        int utf8_len = WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, nullptr, 0, nullptr, nullptr);
        if (utf8_len > 0) {
            out.path.resize(static_cast<size_t>(utf8_len - 1));
            WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, out.path.data(), utf8_len, nullptr, nullptr);
        }

        std::string line, section;
        float slider_mult = 1.4f;
        std::vector<timing_pt> tps;

        while (std::getline(f, line)) {
            if (line.empty()) continue;
            if (line.front() == '[') { section = line; continue; }

            if (section == "[Difficulty]") {
                if (line.rfind("CircleSize:", 0) == 0)
                    out.cs = std::stof(line.substr(11));
                else if (line.rfind("SliderMultiplier:", 0) == 0)
                    slider_mult = std::stof(line.substr(17));
            }
            else if (section == "[TimingPoints]") {
                auto v = split_csv(line);
                if (v.size() < 2) continue;
                timing_pt tp{};
                tp.offset = std::stoi(v[0]);
                tp.beat_len = std::stof(v[1]);
                tp.uninherited = (v.size() >= 7) ? (std::stoi(v[6]) != 0) : (tp.beat_len >= 0.f);
                tps.push_back(tp);
            }
            else if (section == "[HitObjects]") {
                auto v = split_csv(line);
                if (v.size() < 4) continue;

                hit_obj obj{};
                obj.x = static_cast<float>(std::stoi(v[0]));
                obj.y = static_cast<float>(std::stoi(v[1]));
                obj.start_ms = std::stoi(v[2]);
                obj.type = static_cast<uint8_t>(std::stoi(v[3]));
                obj.end_ms = obj.start_ms;

                if (obj.type & slider) {
                    if (v.size() >= 8) {
                        int32_t rep = std::stoi(v[6]);
                        if (rep < 1) rep = 1;
                        float length = std::stof(v[7]);
                        float bl = beat_len_at(tps, obj.start_ms);

                        obj.curve = v[5];
                        obj.slider_len = length;
                        obj.slider_rep = rep;

                        if (slider_mult > 0.f && bl > 0.f && length > 0.f) {
                            float one_lap = (length / (slider_mult * 100.f)) * bl;
                            obj.end_ms = obj.start_ms + static_cast<int32_t>(std::ceil(one_lap * static_cast<float>(rep)));
                        }
                    }
                }
                else if (obj.type & spinner) {
                    if (v.size() >= 6) {
                        int32_t val = std::stoi(v[5]);
                        obj.end_ms = (val > obj.start_ms + 100) ? val : obj.start_ms + 3000;
                    } else {
                        obj.end_ms = obj.start_ms + 3000;
                    }
                }
                else {
                    obj.end_ms = obj.start_ms + 100; // circle: 100ms window
                }

                out.objects.push_back(obj);
            }
        }

        std::sort(out.objects.begin(), out.objects.end(),
            [](const hit_obj& a, const hit_obj& b) { return a.start_ms < b.start_ms; });

        apply_stacking(out.objects);
        out.loaded = !out.objects.empty();
        return out.loaded;
    }
}
