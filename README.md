<div align="center">

# osu-helper

**A relax & assist tool for osu!lazer**

Reads game state from memory, parses beatmaps from disk, and injects
human-like key presses with configurable timing jitter and alternation.

[Build](#building) · [Usage](#usage) · [Configuration](#configuration-reference) · [Detection](#detection-analysis)

</div>

---

## Table of Contents

- [Description](#description)
- [Features](#features)
- [Architecture](#architecture)
- [Building](#building)
- [Usage](#usage)
- [Configuration Reference](#configuration-reference)
- [Detection Analysis](#detection-analysis)
- [Project Structure](#project-structure)
- [Credits](#credits)

---

## Description

**osu-helper** is a Windows-only C++20 console application that automates the
*relax* component of osu! gameplay. It attaches to a running osu!lazer process,
reads the current game time and beatmap metadata from .NET managed memory,
loads the full `.osu` file from the lazer data directory, and schedules key
presses with Gaussian timing jitter, skewed hold durations, and configurable
K1/K2 alternation — mimicking human tapping patterns.

The tool hides its console window on startup, writes timestamped diagnostics
to `debug.log`, and hot-reloads `config.ini` every 2 seconds so you can tune
parameters mid-play without restarting.

---

## Features

| Feature | Description |
|---|---|
| **Memory-based game reading** | Scans osu!lazer process memory for an anchor pattern, then follows pointer chains to read clock time, beatmap hash, map ID, and play state. No hooks or DLL injection. |
| **Beatmap parsing** | Full `.osu` file parser: handles circles, sliders (with repeat calculation from timing points), and spinners. Supports stacking detection. |
| **Lazer data resolution** | Auto-discovers the lazer content-addressed `files/` store under `%LocalAppData%\osu` or `%AppData%\osu` and resolves beatmaps by hash or BeatmapID. |
| **Human-like timing** | Gaussian jitter on hit timing (`±12ms` default), skewed hold duration distributions (separate per-key), and configurable floor/ceiling bounds. |
| **Key alternation** | Automatic K1/K2 alternation with BPM threshold for singletap→alternate switching. Force-singletap mode available. |
| **Hot-reload config** | `config.ini` is polled every 2 seconds via `FILETIME` change detection. Edit and save — changes take effect within ~2s. |
| **Compile-time string obfuscation** | All sensitive strings (process names, paths) are XOR-obfuscated at compile time with position-dependent keys, invisible in the binary. |
| **Foreground detection** | Only injects keys when osu! is the foreground window. |
| **Pause/Resume toggle** | Press `Insert` to pause/resume the bot at any time. Keys are released on pause. |
| **Debug logging** | Timestamped log written to `debug.log` alongside the executable. |

---

## Architecture

```
┌─────────────────────────────────────────────────────────────────────┐
│                           main.cpp                                  │
│  ┌──────────┐  ┌───────────┐  ┌──────────┐  ┌───────────────────┐  │
│  │ Auto-    │  │  Tick     │  │  Config  │  │  Foreground       │  │
│  │ Attach   │→ │  Loop     │← │  Reload  │  │  Check            │  │
│  │ (2s)     │  │  (~500Hz) │  │  (2s)    │  │  (GetForeground)  │  │
│  └──────────┘  └─────┬─────┘  └──────────┘  └───────────────────┘  │
│                      │                                              │
│         ┌────────────┼────────────┐                                 │
│         ▼            ▼            ▼                                 │
│  ┌────────────┐ ┌──────────┐ ┌──────────┐                          │
│  │ lazer.h    │ │beatmap.h │ │ relax.h  │                          │
│  │            │ │          │ │          │                          │
│  │ Pattern    │ │ .osu     │ │ Schedule │                          │
│  │ scan &     │ │ parser   │ │ queue &  │                          │
│  │ pointer    │ │ (circles,│ │ key      │                          │
│  │ chain walk │ │  sliders,│ │ injection│                          │
│  │            │ │  spinners│ │ (SendIn- │                          │
│  │ Read game  │ │          │ │  put)    │                          │
│  │ time, map  │ │ Timing   │ │          │                          │
│  │ hash, play │ │ points & │ │ Gaussian │                          │
│  │ state from │ │ stacking │ │ jitter & │                          │
│  │ .NET heap  │ │          │ │ hold dur │                          │
│  └─────┬──────┘ └────┬─────┘ └────┬─────┘                          │
│        │             │            │                                 │
│        ▼             ▼            ▼                                 │
│  ┌────────────┐ ┌──────────┐ ┌──────────┐                          │
│  │ process.h  │ │ obf.h    │ │ config.h │                          │
│  │            │ │          │ │          │                          │
│  │ ReadProc-  │ │ Compile- │ │ INI      │                          │
│  │ essMemory  │ │ time XOR │ │ parser & │                          │
│  │ .NET str   │ │ string   │ │ reloader │                          │
│  │ reader     │ │ obfuscate│ │          │                          │
│  └────────────┘ └──────────┘ └──────────┘                          │
│                                                                     │
│  ┌────────────┐ ┌──────────┐                                       │
│  │ playfield.h│ │ human.h  │  (Cursor assist — aim/smooth)        │
│  │ Window     │ │ Eased    │                                       │
│  │ find &     │ │ cursor   │                                       │
│  │ coord      │ │ movement │                                       │
│  │ projection │ │ w/ jitter│                                       │
│  └────────────┘ └──────────┘                                       │
└─────────────────────────────────────────────────────────────────────┘
```

### Data Flow

```
osu!lazer.exe          osu-helper
┌───────────┐         ┌──────────────────────────────────────────┐
│           │  RPM    │  process.h  ─→  lazer.h                 │
│  .NET     │────────→│  (read mem)     (anchor scan +          │
│  Managed  │         │                  pointer chain)          │
│  Heap     │         │       │               │                  │
│           │         │       ▼               ▼                  │
│  Clock ───────────────── game time    beatmap hash             │
│  Screen──────────────── in_play       map_id, set_id           │
│           │         │                      │                   │
└───────────┘         │                      ▼                   │
                      │              beatmap.h (parse .osu)      │
                      │                      │                   │
                      │                      ▼                   │
                      │              relax.h (schedule queue)    │
                      │                      │                   │
                      │                      ▼                   │
                      │              SendInput(K1/K2)            │
                      └──────────────────────────────────────────┘
```

### Pointer Chain (osu!lazer 2026.518.0)

```
Memory scan for anchor bytes (640×480 playfield dimensions)
    │
    ▼
anchor - 0x24 → ExternalLinkOpener
    │
    ▼  (+536)
ExternalLinkOpener.api → APIAccess
    │
    ▼  (+784)
APIAccess.game → Game (m_game_base)
    │
    ├─ (+1232) → BeatmapManager → (+0x20) Bindable → WorkingBeatmap
    │                                          ├─ (+8)  → BeatmapInfo (hash, id)
    │                                          └─ (+16) → BeatmapSetInfo (set id)
    │
    ├─ (+1104) → Clock chain → FramedClock → double time
    │
    └─ (+1536) → ScreenStack → (+800) → stack[] → Player (submitting flag)
```

---

## Building

### Prerequisites

| Requirement | Version |
|---|---|
| **Visual Studio** | 2022 (Community or higher) |
| **Platform** | Windows x64 |
| **C++ Standard** | C++20 (`/std:c++20`) |

### Build Steps

1. **Clone the repository:**

   ```batch
   git clone https://github.com/yourname/osu-helper.git
   cd osu-helper
   ```

2. **Run the build script:**

   ```batch
   build.bat
   ```

   This will:
   - Locate `vcvarsall.bat` from VS 2022 Community
   - Compile with `/O2 /GL /MT /GS- /DNDEBUG` (release, static CRT, no security cookies)
   - Link against `user32`, `kernel32`, `advapi32`, `shlwapi`, `shell32`, `ole32`
   - Output `AppHelper.exe` in the project root

3. **Verify:**

   ```
   [+] Built: AppHelper.exe (XXX bytes)
   ```

### Compiler Flags Explained

| Flag | Purpose |
|---|---|
| `/O2` | Optimize for speed |
| `/GL` | Whole-program optimization (enables LTCG) |
| `/MT` | Static CRT — no MSVCRT DLL dependency |
| `/GS-` | Disable security cookies — smaller binary, removes cookie strings |
| `/DNDEBUG` | Disable debug assertions |
| `/LTCG` | Link-time code generation (pairs with `/GL`) |
| `/OPT:REF` | Strip unreferenced functions |
| `/OPT:ICF` | Fold identical COMDATs |

---

## Usage

### Quick Start

1. **Place `AppHelper.exe` and `config.ini` in the same directory.**
2. **Start osu!lazer** and enter a play (any mode with circles/sliders).
3. **Run `AppHelper.exe`** — the console window will hide automatically.
4. **Play normally** — the bot will inject key presses on the correct timing.

### Controls

| Key | Action |
|---|---|
| **Insert** | Pause / Resume the bot |

### Workflow

```
 1. osu!lazer running
         │
 2. Launch AppHelper.exe
         │
 3. Bot scans memory → finds anchor → attaches
         │
 4. Auto-discovers lazer data dir (AppData\osu\files\)
         │
 5. Enters main loop (~500Hz)
         │
         ├─ Read game time & play state
         ├─ If in play: load beatmap → schedule keys
         ├─ If paused / not in play: release all keys
         ├─ Hot-reload config.ini (every 2s)
         └─ Write debug.log
```

### Tips

- **Edit `config.ini` while playing** — changes apply within ~2 seconds.
- **Check `debug.log`** if something isn't working. Look for `[ATTACH]` and `[MAP]` lines.
- **The bot only activates when osu! is the foreground window** — switch to another window and it stops injecting.
- **Use `manual_offset_ms`** to calibrate timing if your hits are consistently early/late.

---

## Configuration Reference

All settings live in `config.ini` next to the executable.

### General

| Key | Type | Default | Description |
|---|---|---|---|
| `enabled` | bool | `true` | Master on/off switch. Set to `false` to disable all key injection. |

### Timing

| Key | Type | Default | Description |
|---|---|---|---|
| `hit_jitter_ms` | float | `12` | ±ms Gaussian random offset on each hit timing. `5` = tight, `12` = human-like, `20` = loose. |
| `manual_offset_ms` | int | `0` | Global timing offset in ms. Negative = earlier, positive = later. |
| `tick_ms` | int | `2` | Main loop tick interval. `2ms` ≈ 500Hz for precise timing. |
| `tick_jitter_ms` | int | `1` | ±ms random jitter added to each tick sleep. Prevents perfectly periodic execution. |

### Hold Duration

| Key | Type | Default | Description |
|---|---|---|---|
| `hold_center_k1` | float | `65` | K1 (left key) mean hold duration in ms. |
| `hold_spread_k1` | float | `15` | K1 hold duration standard deviation. |
| `hold_center_k2` | float | `75` | K2 (right key) mean hold duration in ms. |
| `hold_spread_k2` | float | `14` | K2 hold duration standard deviation. |
| `hold_floor` | float | `25` | Minimum hold duration (hard clamp). |
| `hold_ceiling` | float | `120` | Maximum hold duration (hard clamp). |

### Alternation

| Key | Type | Default | Description |
|---|---|---|---|
| `singletap_mode` | bool | `false` | Force singletap (K1 only). If `true`, alternation only triggers above the BPM threshold. |
| `bpm_alternate_threshold` | int | `120` | BPM above which to force alternation (even in singletap mode). |

### Keys

| Key | Type | Default | Description |
|---|---|---|---|
| `left_key` | int | `90` | Virtual key code for K1. `90` = Z, `88` = X. |
| `right_key` | int | `88` | Virtual key code for K2. `88` = X, `90` = Z. |

### Recommended Configurations

**Aggressive (fast maps):**
```ini
hit_jitter_ms=5
hold_center_k1=45
hold_center_k2=50
hold_spread_k1=8
hold_spread_k2=8
tick_ms=1
```

**Human-like (general):**
```ini
hit_jitter_ms=12
hold_center_k1=65
hold_center_k2=75
hold_spread_k1=15
hold_spread_k2=14
tick_ms=2
```

**Loose (for visual smoothness):**
```ini
hit_jitter_ms=20
hold_center_k1=80
hold_center_k2=85
hold_spread_k1=20
hold_spread_k2=18
tick_ms=3
```

---

## Detection Analysis

### What Gets Logged / Monitored

| Surface | Risk | Mitigation in osu-helper |
|---|---|---|
| **Process handle** | `OpenProcess` with `VM_READ` only — minimal access rights. No `VM_WRITE`, no `VM_OPERATION`. | Uses `PROCESS_VM_READ \| PROCESS_QUERY_INFORMATION` only. |
| **String literals in binary** | Static strings like `"osu!.exe"` are trivially found by hex scanning. | Compile-time XOR obfuscation (`obf.h`) — strings never appear in `.rdata`. |
| **SendInput usage** | `SendInput` is the standard Windows input API. Both cheats and legitimate tools use it. | Uses `KEYEVENTF_SCANCODE` with `MapVirtualKeyA` for scan-code based injection. `dwExtraInfo` is set to 0. |
| **Timing patterns** | Perfectly periodic key presses are suspicious. | Gaussian jitter (`±12ms`), skewed hold durations, tick jitter (`±1ms`), and separate K1/K2 parameters. |
| **Key alternation** | Bot-like perfect alternation at all BPMs is detectable. | BPM-aware alternation threshold, singletap mode with forced switch, asymmetric K1/K2 hold distributions. |
| **No writing to game memory** | Write access triggers anti-cheat heuristics aggressively. | Read-only process access. No `WriteProcessMemory`, no DLL injection, no hooks. |
| **Console window visibility** | A visible console with suspicious output could be screen-captured. | `ShowWindow(GetConsoleWindow(), SW_HIDE)` on startup. |
| **Memory scan footprint** | `VirtualQueryEx` + `ReadProcessMemory` loops across all regions. | Only reads committed, readable regions. Scanning is O(n) over memory map. |

### Anti-Cheat Landscape (osu!)

| System | What it checks | osu-helper's position |
|---|---|---|
| **osu! client-side** | Replay consistency (UR, UR variance, key overlap timing) | Gaussian jitter + hold spread + per-key parameters introduce realistic variance |
| **Server-side replay analysis** | Statistical distribution of hit errors, hold durations | Skewed normal distributions with separate K1/K2 parameters avoid the "too perfect" fingerprint |
| **Warden-style checks** | Loaded modules, window names, known tool signatures | No DLLs, no window classes, obfuscated strings, single-file console app |
| **Report-based review** | Human moderators review suspicious plays | Behavioral tuning (jitter, alternation) reduces visual suspicion |

### Remaining Risks

- **Signature scanning**: If the binary is shared, its hash can be blocklisted. The obfuscation only helps against static string extraction.
- **Behavioral analysis at scale**: Statistical tests over many plays can detect unusually consistent patterns even with jitter. Tune parameters to match your own skill level.
- **Kernel-level AC**: osu! currently does not use kernel anti-cheat, but if it ever does, `ReadProcessMemory` calls would be intercepted.

---

## Project Structure

```
osu-assist/
├── AppHelper.exe          # Compiled binary
├── build.bat              # MSVC build script
├── config.ini             # Runtime configuration (hot-reloadable)
├── debug.log              # Timestamped diagnostic output
├── README.md              # This file
└── src/
    ├── main.cpp           # Entry point, main loop, attach logic
    ├── process.h          # Process handle, ReadProcessMemory, .NET string reader
    ├── lazer.h            # Memory scanning, pointer chains, game state reader
    ├── beatmap.h          # .osu file parser (timing points, hit objects, stacking)
    ├── relax.h            # Key scheduling, Gaussian jitter, SendInput injection
    ├── aim.h              # Cursor smoothing (Brownian noise, EMA, angle gate)
    ├── human.h            # Human-like cursor movement (ease-in-out, jitter)
    ├── playfield.h        # Window finding, coordinate projection (osu!→screen)
    ├── config.h           # INI parser, FILETIME-based hot-reload
    ├── obf.h              # Compile-time XOR string obfuscation (narrow + wide)
    └── dbg.h              # Timestamped file logger
```

### Module Responsibilities

| Module | Role |
|---|---|
| `main.cpp` | Orchestrator — attach, tick loop, config reload, pause toggle |
| `process.h` | Low-level Windows process memory access |
| `lazer.h` | osu!lazer-specific: pattern scanning, .NET heap traversal |
| `beatmap.h` | `.osu` format: difficulty, timing points, hit objects, slider math |
| `relax.h` | Core relax logic: scheduling, key press/release via SendInput |
| `aim.h` | Cursor assist with correlated noise and EMA smoothing |
| `human.h` | Natural cursor movement with easing and micro-jitter |
| `playfield.h` | osu! coordinate space → screen pixel projection |
| `config.h` | INI parsing with hot-reload via FILETIME polling |
| `obf.h` | Compile-time string XOR (position-dependent key derivation) |
| `dbg.h` | Thread-safe timestamped file logging |

---

## Credits

- **osu!** by [peppy](https://osu.ppy.sh/users/2) — the rhythm game
- **osu!lazer** — the open-source rewrite ([GitHub](https://github.com/ppy/osu))
- Built with C++20 and the Windows API
- No third-party libraries — single compilation unit, zero dependencies

---

<div align="center">

**osu-helper** — Read. Parse. Inject. Relax.

</div>
