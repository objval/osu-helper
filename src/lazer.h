#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "process.h"
#include "obf.h"
#include "dbg.h"
#include <cstdint>
#include <string>
#include <Windows.h>
#include <ShlObj.h>
#include <filesystem>

namespace lazer {

    // offset table for osu!lazer 2026.518.0
    // these change every lazer update — must be updated per version
    struct offsets_t {
        // pointer chain from anchor to game base
        uint32_t ext_link_opener_api    = 536;
        uint32_t api_access_game        = 784;

        // game state reading
        uint32_t game_beatmap_clock     = 1232;
        uint32_t game_beatmap           = 1104;
        uint32_t game_api               = 1080;
        uint32_t game_screen_stack      = 1536;
        uint32_t screen_stack_stack     = 800;
        uint32_t framed_clock_final     = 528;
        uint32_t framed_clock_time      = 48;
        uint32_t working_map_info       = 8;
        uint32_t working_map_set_info   = 16;
        uint32_t map_info_online_id     = 140;
        uint32_t map_info_hash          = 80;
        uint32_t map_info_difficulty    = 24;
        uint32_t set_info_online_id     = 48;
        uint32_t player_api             = 1008;
        uint32_t submitting_player_api  = 1264;
        uint32_t player_drawable_rt     = 1112;
        uint32_t bindable_value         = 0x20;
        uint32_t array_first_elem       = 0x10;
    };

    // anchor pattern to find ExternalLinkOpener in lazer memory
    // this contains the playfield dimensions (640x480 as floats)
    inline constexpr const char* k_anchor =
        "00 00 80 44 00 00 40 44 00 00 00 00 ? ? ? ? 00 00 00 00";

    enum class game_state_t : int32_t {
        main_menu = 0,
        edit = 1,
        play = 2,
        exit = 3,
        select_edit = 4,
        select_play = 5,
        unknown = 12
    };

    struct state_t {
        bool attached = false;
        bool in_play  = false;
        int32_t cur_time = 0;
        int32_t map_id = 0;
        int32_t set_id = 0;
        std::string beatmap_hash;
        std::string beatmap_version;
        std::string songs_path;
    };

    class c_lazer {
    public:
        bool attach(mem::c_process& proc) {
            m_game_base = 0;
            if (proc.is_32bit()) return false;

            MEMORY_BASIC_INFORMATION mbi{};
            uint64_t addr = 0;
            HANDLE h = proc.handle();
            int regions_scanned = 0;
            int regions_readable = 0;

            while (VirtualQueryEx(h, reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi))) {
                if (mbi.State == MEM_COMMIT &&
                    (mbi.Protect == PAGE_READWRITE || mbi.Protect == PAGE_READONLY ||
                     mbi.Protect == PAGE_EXECUTE_READWRITE || mbi.Protect == PAGE_EXECUTE_READ)) {

                    regions_scanned++;
                    auto base = reinterpret_cast<uint64_t>(mbi.BaseAddress);
                    SIZE_T region_size = mbi.RegionSize;
                    if (region_size > 64 * 1024 * 1024) region_size = 64 * 1024 * 1024;
                    std::vector<uint8_t> buf(region_size);
                    SIZE_T read = 0;
                    if (ReadProcessMemory(h, mbi.BaseAddress, buf.data(), region_size, &read) && read >= 20) {
                        regions_readable++;
                        uint64_t found = scan_pattern(buf.data(), read, base);
                        if (found) {
                            dbg::log("[LAZER] anchor found at 0x" + std::to_string(found));
                            uint64_t elo = found - 0x24;
                            uint64_t elo_val = proc.read<uint64_t>(elo);
                            dbg::log("[LAZER] ELO ptr at 0x" + std::to_string(elo) + " = 0x" + std::to_string(elo_val));
                            if (elo_val) {
                                uint64_t api = proc.read<uint64_t>(elo_val + m_off.ext_link_opener_api);
                                dbg::log("[LAZER] API at elo+536 = 0x" + std::to_string(api));
                                if (api) {
                                    m_game_base = proc.read<uint64_t>(api + m_off.api_access_game);
                                    dbg::log("[LAZER] Game at api+784 = 0x" + std::to_string(m_game_base));
                                    if (m_game_base) return true;
                                }
                            }
                        }
                    }
                }
                addr = reinterpret_cast<uint64_t>(mbi.BaseAddress) + mbi.RegionSize;
            }
            dbg::log("[LAZER] scan done: " + std::to_string(regions_scanned) + " regions, " +
                     std::to_string(regions_readable) + " readable");
            return false;
        }

        void update(mem::c_process& proc, state_t& st) {
            st.attached = proc.valid() && m_game_base != 0;
            st.in_play = false;
            if (!m_game_base) return;

            // read beatmap clock -> current time
            auto clock = proc.read<uint64_t>(m_game_base + m_off.game_beatmap_clock);
            if (clock) {
                auto final_src = proc.read<uint64_t>(clock + m_off.framed_clock_final);
                if (final_src) {
                    double t = proc.read<double>(final_src + m_off.framed_clock_time);
                    st.cur_time = static_cast<int32_t>(t);
                }
            }

            // read beatmap info (id, hash, difficulty name)
            auto bm_bindable = proc.read<uint64_t>(m_game_base + m_off.game_beatmap);
            if (bm_bindable) {
                auto working = proc.read<uint64_t>(bm_bindable + m_off.bindable_value);
                if (working) {
                    auto info = proc.read<uint64_t>(working + m_off.working_map_info);
                    auto set  = proc.read<uint64_t>(working + m_off.working_map_set_info);
                    if (info) {
                        st.map_id = proc.read<int32_t>(info + m_off.map_info_online_id);
                        proc.read_dotnet_string(info + m_off.map_info_hash, st.beatmap_hash);
                        proc.read_dotnet_string(info + m_off.map_info_difficulty, st.beatmap_version);
                    }
                    if (set) {
                        st.set_id = proc.read<int32_t>(set + m_off.set_info_online_id);
                    }
                }
            }

            // check if we're in play state by walking screen stack
            auto screen_stack = proc.read<uint64_t>(m_game_base + m_off.game_screen_stack);
            auto stack = screen_stack ? proc.read<uint64_t>(screen_stack + m_off.screen_stack_stack) : 0;
            auto count = stack ? proc.read<int32_t>(stack + 0x10) : 0;

            if (!screen_stack || !stack || count <= 0) return;

            auto items = proc.read<uint64_t>(stack + 0x8);
            auto current = proc.read<uint64_t>(
                items + m_off.array_first_elem + static_cast<uint64_t>(count - 1) * 8);

            auto base_api = proc.read<uint64_t>(m_game_base + m_off.game_api);
            auto screen_api = proc.read<uint64_t>(current + m_off.submitting_player_api);
            if (!screen_api || screen_api != base_api)
                screen_api = proc.read<uint64_t>(current + m_off.player_api);

            auto drawable_rt = proc.read<uint64_t>(current + m_off.player_drawable_rt);

            if (screen_api && screen_api == base_api && drawable_rt != 0) {
                st.in_play = true;
            }
        }

        // resolve lazer data directory (where beatmaps are stored)
        static std::wstring find_data_dir() {
            wchar_t local[MAX_PATH]{}, roaming[MAX_PATH]{};
            SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, local);
            SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, roaming);

            std::vector<std::wstring> candidates;
            if (roaming[0]) candidates.push_back(std::wstring(roaming) + OBF_W(L"\\osu"));
            if (local[0])   candidates.push_back(std::wstring(local) + OBF_W(L"\\osu"));
            if (local[0])   candidates.push_back(std::wstring(local) + OBF_W(L"\\osulazer\\current"));

            // pick the one with the most files in /files/ (content-addressed store)
            std::wstring best;
            size_t best_count = 0;
            for (auto& c : candidates) {
                auto files = std::filesystem::path(c) / L"files";
                if (!std::filesystem::exists(files)) continue;
                size_t n = 0;
                try {
                    for (auto& e : std::filesystem::recursive_directory_iterator(
                            files, std::filesystem::directory_options::skip_permission_denied))
                        if (e.is_regular_file()) ++n;
                } catch (...) { continue; }
                if (n > best_count) { best_count = n; best = c; }
            }
            return best;
        }

    private:
        offsets_t m_off;
        uint64_t m_game_base = 0;

        // scan buffer for anchor pattern
        static uint64_t scan_pattern(const uint8_t* data, size_t size, uint64_t base_addr) {
            // pattern: 00 00 80 44 00 00 40 44 00 00 00 00 ?? ?? ?? ?? 00 00 00 00
            static const uint8_t pat[] = { 0x00,0x00,0x80,0x44,0x00,0x00,0x40,0x44,0x00,0x00,0x00,0x00 };
            static const uint8_t msk[] = { 0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF };
            // bytes 12-15 are wildcards (offset pointer), bytes 16-19 must be 00
            static const uint8_t tail[] = { 0x00,0x00,0x00,0x00 };
            constexpr size_t plen = 12;
            constexpr size_t total = 20;

            if (size < total) return 0;
            for (size_t i = 0; i <= size - total; ++i) {
                bool match = true;
                for (size_t j = 0; j < plen; ++j) {
                    if ((data[i + j] & msk[j]) != (pat[j] & msk[j])) { match = false; break; }
                }
                if (!match) continue;
                // check tail (bytes 16-19 = 00 00 00 00)
                for (size_t j = 0; j < 4; ++j) {
                    if (data[i + 16 + j] != tail[j]) { match = false; break; }
                }
                if (match) return base_addr + i;
            }
            return 0;
        }
    };
}
