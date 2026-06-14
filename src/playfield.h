#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <cstdint>
#include <cmath>
#include <algorithm>
#include "obf.h"

namespace pf {

    struct rect_t { int l, t, r, b; };

    struct point_t { int x, y; };

    // find osu! window by PID
    struct enum_ctx { DWORD pid; HWND best; LONG best_area; };

    inline BOOL CALLBACK enum_proc(HWND hwnd, LPARAM lp) {
        auto* ctx = reinterpret_cast<enum_ctx*>(lp);
        DWORD wpid = 0;
        GetWindowThreadProcessId(hwnd, &wpid);
        if (wpid != ctx->pid) return TRUE;
        if (!IsWindowVisible(hwnd)) return TRUE;

        wchar_t cls[256]{};
        GetClassNameW(hwnd, cls, 256);
        wchar_t title[256]{};
        GetWindowTextW(hwnd, title, 256);
        bool match = (wcscmp(cls, OBF_W(L"osu!")) == 0) || (wcsstr(title, OBF_W(L"osu")) != nullptr);
        if (!match) return TRUE;

        RECT rc{};
        if (!GetClientRect(hwnd, &rc)) return TRUE;
        LONG area = (rc.right - rc.left) * (rc.bottom - rc.top);
        if (area > ctx->best_area) {
            ctx->best_area = area;
            ctx->best = hwnd;
        }
        return TRUE;
    }

    inline HWND find_window(DWORD pid) {
        enum_ctx ctx{ pid, nullptr, 0 };
        EnumWindows(enum_proc, reinterpret_cast<LPARAM>(&ctx));
        return ctx.best;
    }

    inline bool get_client_rect(HWND hwnd, rect_t& out) {
        RECT rc{};
        if (!GetClientRect(hwnd, &rc)) return false;
        POINT tl{ rc.left, rc.top };
        POINT br{ rc.right, rc.bottom };
        if (!ClientToScreen(hwnd, &tl) || !ClientToScreen(hwnd, &br)) return false;
        out = { tl.x, tl.y, br.x, br.y };
        return (out.r > out.l && out.b > out.t);
    }

    // project osu! playfield coords (0-512, 0-384) to screen pixels
    // applies stacking offset
    inline point_t to_screen(float ox, float oy, const rect_t& win, int32_t stack_idx = 0, int y_off = 17) {
        float wh = static_cast<float>(win.b - win.t) * 0.8f;
        float ww = wh * (4.f / 3.f);
        float scale = ww / 512.f;
        float offx = (static_cast<float>(win.r - win.l) - ww) * 0.5f;
        float offy = (static_cast<float>(win.b - win.t) - wh) * 0.5f;
        float stack_off = -static_cast<float>(stack_idx) * 6.f * scale;

        int sx = static_cast<int>(win.l + offx + ox * scale + stack_off + 0.5f);
        int sy = static_cast<int>(win.t + offy + oy * scale + stack_off + static_cast<float>(y_off) + 0.5f);
        return { sx, sy };
    }

    // hit radius in screen pixels for a given CS
    inline float hit_radius(float cs, const rect_t& win) {
        float wh = static_cast<float>(win.b - win.t) * 0.8f;
        float scale = (wh * (4.f / 3.f)) / 512.f;
        float r = 54.4f - 4.48f * cs;
        return std::max(8.f, r * scale);
    }
}
