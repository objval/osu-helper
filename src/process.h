#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <cstdint>
#include <Windows.h>
#include <TlHelp32.h>
#include <string>
#include <vector>

namespace mem {

    inline int32_t find_pid(const wchar_t* name) {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return 0;

        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        int32_t pid = 0;

        if (Process32FirstW(snap, &pe)) {
            do {
                if (_wcsicmp(pe.szExeFile, name) == 0) {
                    pid = static_cast<int32_t>(pe.th32ProcessID);
                    break;
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
        return pid;
    }

    class c_process {
    public:
        c_process() = default;
        ~c_process() { close(); }

        c_process(const c_process&) = delete;
        c_process& operator=(const c_process&) = delete;

        bool open(int32_t pid) {
            close();
            if (!pid) return false;

            // minimal access: read + query only
            m_handle = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, static_cast<DWORD>(pid));
            if (!m_handle) return false;

            m_pid = pid;

            BOOL wow64 = FALSE;
            IsWow64Process(m_handle, &wow64);
            m_32bit = wow64 != FALSE;

            return true;
        }

        void close() {
            if (m_handle) { CloseHandle(m_handle); m_handle = nullptr; }
            m_pid = 0;
            m_32bit = false;
        }

        [[nodiscard]] bool valid() const { return m_handle != nullptr; }
        [[nodiscard]] HANDLE handle() const { return m_handle; }
        [[nodiscard]] int32_t pid() const { return m_pid; }
        [[nodiscard]] bool is_32bit() const { return m_32bit; }

        template<typename T>
        T read(uint64_t addr) const {
            T val{};
            if (m_handle && addr)
                ReadProcessMemory(m_handle, reinterpret_cast<LPCVOID>(addr), &val, sizeof(T), nullptr);
            return val;
        }

        bool read_buffer(uint64_t addr, void* buf, size_t size) const {
            if (!m_handle || !addr || !buf || !size) return false;
            SIZE_T read = 0;
            return ReadProcessMemory(m_handle, reinterpret_cast<LPCVOID>(addr), buf, size, &read) && read == size;
        }

        // read a .NET string object (UTF-16) from memory
        bool read_dotnet_string(uint64_t field_addr, std::string& out) const {
            out.clear();
            if (!field_addr) return false;

            // deref the string pointer field
            uint64_t str_obj = m_32bit
                ? static_cast<uint64_t>(read<uint32_t>(field_addr))
                : read<uint64_t>(field_addr);

            if (!str_obj) return false;

            // .NET string layout (64-bit): length at +0x10, chars at +0x14
            // (32-bit): length at +0x4, chars at +0x8
            const int32_t len_off = m_32bit ? 0x4 : 0x10;
            const int32_t chr_off = m_32bit ? 0x8 : 0x14;

            int32_t len = read<int32_t>(str_obj + len_off);
            if (len <= 0 || len > 1024) return false;

            std::vector<wchar_t> buf(static_cast<size_t>(len) + 1, L'\0');
            if (!read_buffer(str_obj + chr_off, buf.data(), static_cast<size_t>(len) * sizeof(wchar_t)))
                return false;

            int utf8_len = WideCharToMultiByte(CP_UTF8, 0, buf.data(), len, nullptr, 0, nullptr, nullptr);
            if (utf8_len <= 0) return false;

            out.resize(static_cast<size_t>(utf8_len));
            WideCharToMultiByte(CP_UTF8, 0, buf.data(), len, out.data(), utf8_len, nullptr, nullptr);
            return true;
        }

    private:
        HANDLE m_handle = nullptr;
        int32_t m_pid = 0;
        bool m_32bit = false;
    };
}
