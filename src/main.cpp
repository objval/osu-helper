// osu-assist — relax bot for osu!lazer
// press Insert to pause/resume, edit config.ini while playing

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "config.h"
#include "process.h"
#include "lazer.h"
#include "beatmap.h"
#include "relax.h"
#include "obf.h"
#include "dbg.h"

#include <Windows.h>
#include <random>
#include <filesystem>
#include <string>
#include <fstream>
#include <sstream>

namespace {

    std::wstring find_lazer_beatmap(const std::wstring& dd, const std::string& hash) {
        if (dd.empty() || hash.empty()) return L"";
        std::string h = hash;
        for (auto& c : h) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        auto root = std::filesystem::path(dd) / L"files";
        auto wh = std::wstring(h.begin(), h.end());
        if (h.size() >= 1) { auto p = root / std::wstring(1, static_cast<wchar_t>(h[0])) / wh; if (std::filesystem::is_regular_file(p)) return p.wstring(); }
        if (h.size() >= 2) { auto p = root / std::wstring(h.begin(), h.begin()+2) / wh; if (std::filesystem::is_regular_file(p)) return p.wstring(); }
        return L"";
    }

    std::wstring find_by_id(const std::wstring& dd, int32_t map_id) {
        if (dd.empty() || map_id <= 0) return L"";
        auto root = std::filesystem::path(dd) / L"files";
        if (!std::filesystem::exists(root)) return L"";
        try {
            for (auto& e : std::filesystem::recursive_directory_iterator(root, std::filesystem::directory_options::skip_permission_denied)) {
                if (!e.is_regular_file()) continue;
                std::ifstream f(e.path()); if (!f) continue;
                std::string line; size_t n = 0;
                while (n < 256 && std::getline(f, line)) {
                    ++n;
                    if (line.find("BeatmapID:") != std::string::npos) {
                        auto pos = line.find(':');
                        if (pos != std::string::npos) { try { if (std::stoi(line.substr(pos+1)) == map_id) return e.path().wstring(); } catch(...){} }
                    }
                    if (line.find("[HitObjects]") != std::string::npos) break;
                }
            }
        } catch(...) {}
        return L"";
    }

    bool is_foreground(DWORD pid) {
        HWND fg = GetForegroundWindow(); if (!fg) return false;
        DWORD fp = 0; GetWindowThreadProcessId(fg, &fp); return fp == pid;
    }

    struct ctx_t {
        mem::c_process proc;
        lazer::c_lazer client;
        lazer::state_t game;
        bm::beatmap_t map;
        relax::state_t rx;
        cfg::settings_t cfg;
        cfg::reloader_t reloader;
        std::wstring data_dir;
        std::string last_sig;
        std::mt19937 rng{std::random_device{}()};
        bool was_play = false;
        bool paused = false;
        int tick_count = 0;
    };

    void reset_map(ctx_t& c) {
        c.map = {}; c.last_sig.clear(); relax::reset(c.rx);
        dbg::log("[MAP] reset");
    }

    bool ensure_beatmap(ctx_t& c) {
        auto& g = c.game;
        std::string sig = std::to_string(g.map_id)+"|"+std::to_string(g.set_id)+"|"+g.beatmap_hash+"|"+g.beatmap_version;
        if (c.map.loaded && sig == c.last_sig) return true;
        auto path = find_lazer_beatmap(c.data_dir, g.beatmap_hash);
        if (path.empty() && g.map_id > 0) path = find_by_id(c.data_dir, g.map_id);
        if (path.empty()) return false;
        if (!bm::parse(path, c.map)) return false;
        c.last_sig = sig;
        dbg::log("[MAP] loaded: " + std::to_string(c.map.objects.size()) + " objects, CS=" + std::to_string(c.map.cs));
        return true;
    }

    void tick(ctx_t& c) {
        c.client.update(c.proc, c.game);
        c.tick_count++;

        if (c.was_play && !c.game.in_play) reset_map(c);
        c.was_play = c.game.in_play;

        if (!c.game.in_play || !c.cfg.enabled || c.paused) return;
        if (!is_foreground(c.proc.pid())) return;
        if (!ensure_beatmap(c)) return;

        relax::relax_config_t rc{};
        rc.enabled = true;
        rc.hit_jitter_ms = c.cfg.hit_jitter_ms;
        rc.timing_bias_ms = c.cfg.timing_bias_ms;
        rc.bpm_jitter_scale = c.cfg.bpm_jitter_scale;
        rc.hold_center_k1 = c.cfg.hold_center_k1;
        rc.hold_spread_k1 = c.cfg.hold_spread_k1;
        rc.hold_center_k2 = c.cfg.hold_center_k2;
        rc.hold_spread_k2 = c.cfg.hold_spread_k2;
        rc.hold_floor = c.cfg.hold_floor;
        rc.hold_ceiling = c.cfg.hold_ceiling;
        rc.bpm_hold_scale = c.cfg.bpm_hold_scale;
        rc.error_chance = c.cfg.error_chance;
        rc.error_multiplier = c.cfg.error_multiplier;
        rc.release_jitter_ms = c.cfg.release_jitter_ms;
        rc.manual_offset_ms = c.cfg.manual_offset_ms;
        rc.bpm_alternate_threshold = c.cfg.bpm_alternate_threshold;
        rc.singletap_mode = c.cfg.singletap_mode;
        rc.fatigue_rate = c.cfg.fatigue_rate;
        rc.fatigue_max = c.cfg.fatigue_max;

        relax::update(c.rx, rc, c.game.cur_time, true, c.map,
                      static_cast<WORD>(c.cfg.left_key), static_cast<WORD>(c.cfg.right_key));

        if (c.tick_count % 500 == 0) {
            dbg::log("[RX] t=" + std::to_string(c.game.cur_time) +
                     " queue=" + std::to_string(c.rx.queue.size()) +
                     " k1=" + std::to_string(c.rx.k1_down) +
                     " k2=" + std::to_string(c.rx.k2_down));
        }
    }
}

int main() {
    ShowWindow(GetConsoleWindow(), SW_HIDE);
    dbg::init();
    dbg::log("=== relax bot starting ===");

    ctx_t ctx;
    ctx.reloader.init();
    ctx.cfg = ctx.reloader.current;

    dbg::log("config: jitter=" + std::to_string(ctx.cfg.hit_jitter_ms) +
             " hold_k1=" + std::to_string(ctx.cfg.hold_center_k1) +
             " hold_k2=" + std::to_string(ctx.cfg.hold_center_k2));

    uint64_t last_reload = GetTickCount64();

    while (true) {
        if (GetAsyncKeyState(VK_INSERT) & 1) {
            ctx.paused = !ctx.paused;
            if (ctx.paused) relax::release_all(ctx.rx);
            dbg::log(std::string("[KILL] ") + (ctx.paused ? "PAUSED" : "RESUMED"));
        }

        uint64_t now = GetTickCount64();
        if (now - last_reload > 2000) {
            if (ctx.reloader.poll()) ctx.cfg = ctx.reloader.current;
            last_reload = now;
        }

        if (!ctx.proc.valid()) {
            int32_t pid = mem::find_pid(OBF_W(L"osu!.exe"));
            if (pid && ctx.proc.open(pid)) {
                if (ctx.client.attach(ctx.proc)) {
                    ctx.data_dir = lazer::c_lazer::find_data_dir();
                    dbg::log("[ATTACH] game base found!");
                } else { ctx.proc.close(); }
            }
            if (!ctx.proc.valid()) { Sleep(2000); continue; }
        }

        tick(ctx);

        int sleep_ms = ctx.cfg.tick_ms;
        if (ctx.cfg.tick_jitter_ms > 0) {
            std::uniform_int_distribution<int> d(-ctx.cfg.tick_jitter_ms, ctx.cfg.tick_jitter_ms);
            sleep_ms += d(ctx.rng);
        }
        Sleep(static_cast<DWORD>(std::max(1, sleep_ms)));
    }
}
