<div align="center">

# osu-helper

**A legit relax tool for osu!lazer**

Reads game state from memory, parses beatmaps from disk, and injects
human-like key presses with configurable timing jitter, hold durations,
error injection, and fatigue simulation.

</div>

---

## Features

| Feature | Description |
|---------|-------------|
| **Human-like timing** | Gaussian jitter with early bias, BPM scaling, and fatigue |
| **Variable holds** | Skewed-normal hold durations that vary per key and BPM |
| **Smart alternation** | BPM-aware Z/X alternation with singletap fallback |
| **Error injection** | 5% chance of "bad hits" to mimic human inconsistency |
| **Fatigue simulation** | Timing degrades slightly over long plays |
| **Scancode injection** | Uses KEYEVENTF_SCANCODE, not virtual keys |
| **String obfuscation** | Compile-time XOR — no sensitive strings in binary |
| **Config hot-reload** | Edit config.ini while playing, auto-reloads in 2 seconds |
| **Debug logging** | Optional debug.log for diagnosing timing and key presses |
| **Minimal footprint** | 3 DLL imports, 387KB binary, no overlay, no hooks |

---

## Architecture

```
┌─────────────┐     ┌──────────────┐     ┌──────────────┐
│  main.cpp   │────▶│  lazer.h     │────▶│  process.h   │
│  (game loop)│     │  (pointer    │     │  (memory     │
│             │     │   chain)     │     │   reading)   │
└──────┬──────┘     └──────────────┘     └──────────────┘
       │
       ▼
┌──────────────┐     ┌──────────────┐
│  relax.h     │────▶│  beatmap.h   │
│  (key sched  │     │  (.osu file  │
│   + timing)  │     │   parser)    │
└──────────────┘     └──────────────┘
```

**Data flow:**
1. `process.h` finds osu!.exe PID and opens a read-only handle
2. `lazer.h` scans for an anchor pattern, walks the .NET pointer chain to find the game base
3. `lazer.h` reads game time, beatmap info, and play state from memory
4. `beatmap.h` parses the current .osu file from disk (la zer content-addressed store)
5. `relax.h` schedules key presses at beatmap object times with human-like timing
6. `relax.h` injects keys via SendInput with scancodes

---

## Building

### Prerequisites

- Windows 10/11
- Visual Studio 2022 (any edition) with C++ Desktop workload
- No external dependencies (all libs are Windows SDK)

### Build

```batch
build.bat
```

This calls `vcvarsall.bat x64`, then compiles with:
- `/O2` — optimize for speed
- `/GL /LTCG` — whole-program + link-time optimization
- `/EHsc /MT` — static CRT, no DLL dependencies
- `/GS-` — disable security cookies (smaller binary)
- `/DNDEBUG` — no debug assertions

Output: `AppHelper.exe` (387KB)

---

## Usage

1. Build the project
2. Open osu!lazer
3. Run `AppHelper.exe` (console is hidden automatically)
4. Start a map — **just aim with your mouse, the bot presses Z/X**
5. Edit `config.ini` while playing — changes auto-reload in 2 seconds

### Controls

| Key | Action |
|-----|--------|
| `Insert` | Pause / resume (releases all keys when paused) |

---

## Configuration Reference

All settings in `config.ini`. Edit while playing — auto-reloads.

### Timing

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `hit_jitter_ms` | float | `12` | Base timing jitter (±ms, Gaussian). Lower = tighter |
| `timing_bias_ms` | float | `-2` | Timing bias. Negative = hit early (human players do this) |
| `bpm_jitter_scale` | float | `0.002` | How much BPM increases jitter. `0.002` = +0.2ms per 100 BPM |

### Hold Durations

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `hold_center_k1` | float | `65` | K1 hold duration center (ms) |
| `hold_spread_k1` | float | `15` | K1 hold duration spread (Gaussian) |
| `hold_center_k2` | float | `75` | K2 hold duration center (ms) |
| `hold_spread_k2` | float | `14` | K2 hold duration spread (Gaussian) |
| `hold_floor` | float | `25` | Minimum hold time (ms) |
| `hold_ceiling` | float | `120` | Maximum hold time (ms) |
| `bpm_hold_scale` | float | `0.001` | How much BPM shortens holds. `0.001` = -10ms per 100 BPM |

### Error Injection

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `error_chance` | float | `0.05` | Chance of a "bad hit" (5%). Makes timing distribution wider |
| `error_multiplier` | float | `2.5` | How much worse the bad hit is (2.5x wider jitter) |

### Release

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `release_jitter_ms` | float | `4` | Jitter on key release timing (±ms). Adds realism |

### Global

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `manual_offset_ms` | int | `0` | Global timing offset. Negative = earlier, positive = later |
| `bpm_alternate_threshold` | int | `120` | BPM above which to always alternate |
| `singletap_mode` | bool | `false` | Force singletap (uses K1 only unless BPM > threshold) |

### Fatigue

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `fatigue_rate` | float | `0.0001` | Jitter increase per second of play |
| `fatigue_max` | float | `1.5` | Max fatigue multiplier (1.5 = 50% more jitter) |

### Keys

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `left_key` | int | `90` | Left key VK code (90=Z, 67=C) |
| `right_key` | int | `88` | Right key VK code (88=X, 86=V) |

### System

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `tick_ms` | int | `2` | Main loop sleep (ms). 2 = ~500Hz |
| `tick_jitter_ms` | int | `1` | Random jitter on sleep (±ms) |

---

## Recommended Configurations

### Tight (looks like a skilled player)

```ini
hit_jitter_ms=8
timing_bias_ms=-3
hold_center_k1=55
hold_spread_k1=10
hold_center_k2=60
hold_spread_k2=10
error_chance=0.03
```

### Default (balanced human-like)

```ini
hit_jitter_ms=12
timing_bias_ms=-2
hold_center_k1=65
hold_spread_k1=15
hold_center_k2=75
hold_spread_k2=14
error_chance=0.05
```

### Loose (looks like a casual player)

```ini
hit_jitter_ms=18
timing_bias_ms=-1
hold_center_k1=75
hold_spread_k1=20
hold_center_k2=85
hold_spread_k2=18
error_chance=0.08
```

---

## Detection Analysis

### Import Table

```
KERNEL32.dll  — OpenProcess, ReadProcessMemory, VirtualQueryEx
USER32.dll    — SendInput, GetCursorPos, GetForegroundWindow, MapVirtualKeyA
SHELL32.dll   — SHGetFolderPathW
```

No D3D11, no ImGui, no hooks, no VirtualAlloc, no WriteProcessMemory.

### Anti-Detection Measures

| Measure | Status |
|---------|--------|
| Compile-time string XOR | All sensitive strings obfuscated |
| Read-only process access | VM_READ + QUERY_INFO only |
| Scancode injection | KEYEVENTF_SCANCODE, not virtual keys |
| Zero dwExtraInfo | No injection fingerprint on SendInput |
| Hidden console | SW_HIDE on startup |
| Static CRT | /MT — no MSVCRT dependency |
| No overlay | No D3D11, no DXGI, no window creation |
| No hooks | No WH_MOUSE_LL, no WH_KEYBOARD_LL |
| Config hot-reload | Change settings without restarting |

### Remaining Risks

| Risk | Level | Mitigation |
|------|-------|------------|
| Process handle | Low | Many legitimate tools open osu! handles |
| Memory reads | Low | 2-3 pointer reads per tick, minimal footprint |
| SendInput | Medium | Scancode injection, human-like timing |
| Statistical analysis | Low | Gaussian jitter, error injection, fatigue |

---

## Project Structure

```
osu-helper/
├── README.md              ← this file
├── ARCHITECTURE.md        ← full technical map
├── config.ini             ← runtime settings
├── build.bat              ← MSVC build script
├── .gitignore
└── src/
    ├── main.cpp           ← entry point, game loop
    ├── config.h           ← INI parser, hot-reload
    ├── process.h          ← process attachment, memory reading
    ├── lazer.h            ← lazer pointer chain, game state
    ├── beatmap.h          ← .osu file parser
    ├── relax.h            ← relax bot engine
    ├── obf.h              ← compile-time string obfuscation
    ├── dbg.h              ← debug logging
    ├── playfield.h        ← coordinate projection
    ├── human.h            ← human-like mouse movement
    └── aim.h              ← aim assist engine (unused)
```

---

## How It Works

### Pointer Chain (osu!lazer 2026.518.0)

```
1. Scan for anchor: 1024.0f, 768.0f as floats in memory
2. Go back 0x24 bytes → ExternalLinkOpener pointer
3. Read ExternalLinkOpener + 536 → APIAccess pointer
4. Read APIAccess + 784 → OsuGameBase pointer
5. Read OsuGameBase + 1232 → BeatmapClock → CurrentTime
6. Read OsuGameBase + 1104 → Beatmap → BeatmapInfo
```

### Timing Distribution

```
Human player:    ████░░░░░░  (Gaussian, centered slightly early)
Blatant relax:   ██████████  (uniform, perfect timing every hit)
osu-helper:      █████░░░░░  (Gaussian, early bias, 5% error injection)
```

### Hold Duration

```
Fixed:           ██████████  (same duration every hit)
osu-helper:      █████░░░░░  (skewed-normal, BPM-scaled, per-key variation)
```

---

## Credits

- [osu!](https://osu.ppy.sh) by peppy
- [osu!lazer](https://github.com/ppy/osu) — open source client
- osu! community for beatmap format documentation

---

## License

This project is for educational purposes only.
