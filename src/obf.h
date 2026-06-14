#pragma once
// compile-time string obfuscation — different algorithm from any known implementation
// XOR with position-dependent key derived from line + counter

namespace obf {

    constexpr uint32_t hash32(uint32_t x) {
        x ^= x >> 16; x *= 0x45d9f3bu; x ^= x >> 16; x *= 0x45d9f3bu; x ^= x >> 16;
        return x;
    }

    template<uint8_t K, size_t N>
    struct enc {
        char d[N];
        constexpr enc(const char(&s)[N]) : d{} {
            for (size_t i = 0; i < N; ++i)
                d[i] = static_cast<char>(s[i] ^ static_cast<char>(K + static_cast<uint8_t>(i * 7 + 3)));
        }
        void dec(char* out) const {
            for (size_t i = 0; i < N; ++i)
                out[i] = static_cast<char>(d[i] ^ static_cast<char>(K + static_cast<uint8_t>(i * 7 + 3)));
            out[N - 1] = '\0';
        }
    };

    // wide string obfuscation — stores as XOR'd bytes, decodes to wchar_t at runtime
    template<uint8_t K, size_t N>
    struct wenc {
        // N is number of wchar_t chars (including null). We store N*2 bytes.
        char d[N * 2];
        constexpr wenc(const wchar_t(&s)[N]) : d{} {
            for (size_t i = 0; i < N; ++i) {
                wchar_t c = s[i];
                d[i * 2]     = static_cast<char>((c & 0xFF) ^ (K + static_cast<uint8_t>(i * 7 + 3)));
                d[i * 2 + 1] = static_cast<char>(((c >> 8) & 0xFF) ^ (K + static_cast<uint8_t>(i * 11 + 5)));
            }
        }
        void dec(wchar_t* out) const {
            for (size_t i = 0; i < N; ++i) {
                char lo = d[i * 2]     ^ static_cast<char>(K + static_cast<uint8_t>(i * 7 + 3));
                char hi = d[i * 2 + 1] ^ static_cast<char>(K + static_cast<uint8_t>(i * 11 + 5));
                out[i] = static_cast<wchar_t>(static_cast<unsigned char>(lo) | (static_cast<unsigned char>(hi) << 8));
            }
            out[N - 1] = L'\0';
        }
    };
}

#define _OB_KEY static_cast<uint8_t>(obf::hash32(__LINE__ * 2654435761u ^ __COUNTER__ * 2246822519u) & 0xFF | 1)

// narrow string -> const char*
#define OBF_S(s) ([]() -> const char* { \
    static char _b[sizeof(s)]; \
    constexpr obf::enc<_OB_KEY, sizeof(s)> _e(s); \
    _e.dec(_b); return _b; }())

// wide string -> const wchar_t*  (usage: OBF_W(L"osu!.exe"))
#define OBF_W(s) ([]() -> const wchar_t* { \
    static wchar_t _b[sizeof(s)/sizeof(wchar_t)]; \
    constexpr obf::wenc<_OB_KEY, sizeof(s)/sizeof(wchar_t)> _e(s); \
    _e.dec(_b); return _b; }())
