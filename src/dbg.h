#pragma once
#include <fstream>
#include <mutex>
#include <string>
#include <chrono>
#include <Windows.h>
#include <filesystem>

namespace dbg {

    struct logger_t {
        std::ofstream file;
        std::mutex mtx;
        uint64_t start_ms = GetTickCount64();

        bool open(const std::wstring& path) {
            file.open(path, std::ios::trunc);
            return file.is_open();
        }

        void log(const std::string& msg) {
            std::lock_guard<std::mutex> lock(mtx);
            if (!file) return;
            uint64_t elapsed = GetTickCount64() - start_ms;
            file << "[" << elapsed << "ms] " << msg << std::endl;
        }
    };

    inline logger_t g_log;

    inline bool init() {
        wchar_t buf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        auto dir = std::filesystem::path(buf).parent_path();
        return g_log.open(dir / L"debug.log");
    }

    inline void log(const std::string& msg) {
        g_log.log(msg);
    }
}
