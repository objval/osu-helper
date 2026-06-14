# osu-assist — Complete Architecture Map

## 1. Project Overview

**osu-assist** is a relax bot for osu!lazer. It attaches to the running osu!lazer process, reads game state via memory reads, parses beatmap files from disk, and injects keyboard input via `SendInput` to automatically hit circles/sliders with humanized timing.

**Key features:**
- Runtime memory scanning to find osu!lazer's game base address
- .osu beatmap parsing from lazer's content-addressed file store
- Relax (auto-keypress) with configurable timing jitter, hold durations, alternation
- Aim assist with correlated noise (Brownian motion + mean reversion) and cursor nudging
- Human-like cursor movement via eased interpolation
- Compile-time string obfuscation to avoid static signature detection
- Hot-reloadable config (re-reads `config.ini` every 2s)
- Insert key toggles pause/resume
- Debug logging to `debug.log`

---

## 2. File Dependency Graph

```
main.cpp
├── config.h      (settings_t, reloader_t, parse/load)
│   └── obf.h     (OBF_W macro)
├── process.h     (c_process, find_pid)
├── lazer.h       (c_lazer, state_t, offsets_t)
│   ├── process.h
│   ├── obf.h
│   └── dbg.h
├── beatmap.h     (beatmap_t, hit_obj, timing_pt, parse)
├── relax.h       (state_t, scheduled_t, relax_config_t, update, flush)
│   ├── beatmap.h
│   └── dbg.h
├── obf.h         (enc, wenc, OBF_S, OBF_W)
└── dbg.h         (logger_t, init, log)

playfield.h       (rect_t, point_t, to_screen, hit_radius, find_window)
├── obf.h

human.h           (move_state_t, start_move, update, snap)
└── dbg.h

aim.h             (target_t, noise_t, state_t, find_target, apply, nudge_cursor)
├── beatmap.h
├── playfield.h
└── config.h
```

**Note:** `aim.h`, `playfield.h`, and `human.h` are **not included** by `main.cpp`. They appear to be prepared for a future aim-assist feature but are currently unused in the main loop.

---

## 3. Namespace & Module Breakdown

### 3.1 `obf` — Compile-Time String Obfuscation (`obf.h`)

**Purpose:** XOR-encrypts string literals at compile time to prevent static string analysis (anti-detection).

| Symbol | Type | Description |
|--------|------|-------------|
| `obf::hash32(uint32_t)` | `constexpr fn` | Hash function to derive per-location XOR key from `__LINE__` and `__COUNTER__` |
| `obf::enc<K, N>` | struct | Narrow string (`char[N]`) encrypted at compile time, decrypted at runtime via `dec()` |
| `obf::wenc<K, N>` | struct | Wide string (`wchar_t[N]`) encrypted at compile time, decrypted at runtime via `dec()` |
| `OBF_S(s)` | macro | Returns `const char*` to obfuscated narrow string (decodes on first call, caches in static buffer) |
| `OBF_W(s)` | macro | Returns `const wchar_t*` to obfuscated wide string |

**Algorithm:** Each byte is XOR'd with `K + (i * 7 + 3)` where `K = hash32(__LINE__ * 2654435761u ^ __COUNTER__ * 2246822519u) & 0xFF | 1`. Wide chars use separate lo/hi byte keys with different multipliers (7/3 for lo, 11/5 for hi).

---

### 3.2 `dbg` — Debug Logging (`dbg.h`)

| Symbol | Type | Description |
|--------|------|-------------|
| `dbg::logger_t` | struct | Thread-safe file logger with mutex, timestamps relative to process start |
| `dbg::g_log` | global | Singleton logger instance |
| `dbg::init()` | fn | Opens `debug.log` next to executable |
| `dbg::log(string)` | fn | Writes timestamped message to log file |

---

### 3.3 `mem` — Process Memory Access (`process.h`)

| Symbol | Type | Description |
|--------|------|-------------|
| `mem::find_pid(const wchar_t*)` | fn | Enumerates processes via `CreateToolhelp32Snapshot`, returns PID by name |
| `mem::c_process` | class | RAII wrapper around `OpenProcess` with memory read capabilities |

**`mem::c_process` members:**

| Member | Description |
|--------|-------------|
| `open(int32_t pid)` | Opens process with `VM_READ | QUERY_INFORMATION`, detects WoW64 |
| `close()` | Closes handle |
| `valid()` | Returns true if handle is open |
| `handle()` | Returns raw `HANDLE` |
| `pid()` | Returns process ID |
| `is_32bit()` | Returns WoW64 status |
| `read<T>(uint64_t addr)` | Template: reads `sizeof(T)` bytes from remote address |
| `read_buffer(addr, buf, size)` | Reads arbitrary buffer |
| `read_dotnet_string(field_addr, out)` | Reads .NET `System.String` object: dereferences pointer, reads length (at +0x10 for 64-bit, +0x4 for 32-bit), reads UTF-16 chars, converts to UTF-8 |

---

### 3.4 `cfg` — Configuration (`config.h`)

| Symbol | Type | Description |
|--------|------|-------------|
| `cfg::settings_t` | struct | All configuration values with defaults |
| `cfg::trim(string)` | fn | Whitespace trimmer |
| `cfg::parse(wstring path)` | fn | Parses INI-style key=value file, ignores `#` and `;` comments |
| `cfg::exe_dir()` | fn | Returns directory containing the executable |
| `cfg::config_path()` | fn | Returns `<exe_dir>\config.ini` |
| `cfg::load()` | fn | Shorthand for `parse(config_path())` |
| `cfg::reloader_t` | struct | Hot-reload manager: polls file modification time every cycle, re-parses if changed |

**`cfg::settings_t` fields:**

| Field | Default | Description |
|-------|---------|-------------|
| `enabled` | `true` | Master switch |
| `hit_jitter_ms` | `12.f` | Gaussian timing jitter ±ms |
| `hold_center_k1` | `65.f` | K1 hold duration center (ms) |
| `hold_spread_k1` | `15.f` | K1 hold duration Gaussian spread |
| `hold_center_k2` | `75.f` | K2 hold duration center |
| `hold_spread_k2` | `14.f` | K2 hold duration spread |
| `hold_floor` | `25.f` | Minimum hold time |
| `hold_ceiling` | `120.f` | Maximum hold time |
| `manual_offset_ms` | `0` | Global timing offset |
| `bpm_alternate_threshold` | `120` | BPM above which to force alternation |
| `singletap_mode` | `false` | Force single-key mode |
| `left_key` | `'Z'` (90) | Virtual key code for K1 |
| `right_key` | `'X'` (88) | Virtual key code for K2 |
| `tick_ms` | `2` | Main loop sleep interval |
| `tick_jitter_ms` | `1` | Random ±ms added to tick sleep |

---

### 3.5 `lazer` — osu!lazer Memory Interface (`lazer.h`)

| Symbol | Type | Description |
|--------|------|-------------|
| `lazer::offsets_t` | struct | Version-specific memory offsets for osu!lazer 2026.518.0 |
| `lazer::k_anchor` | constexpr | Byte pattern for finding `ExternalLinkOpener` in memory |
| `lazer::game_state_t` | enum | Game states: main_menu, edit, play, exit, select_edit, select_play, unknown |
| `lazer::state_t` | struct | Current game state snapshot |
| `lazer::c_lazer` | class | Main interface for reading osu!lazer memory |

**`lazer::state_t` fields:**

| Field | Description |
|-------|-------------|
| `attached` | Whether game base was found |
| `in_play` | Whether currently in gameplay |
| `cur_time` | Current beatmap clock time (ms) |
| `map_id` | Online beatmap ID |
| `set_id` | Online beatmap set ID |
| `beatmap_hash` | Content hash of current .osu file |
| `beatmap_version` | Difficulty name |
| `songs_path` | (unused in current code) |

**`lazer::c_lazer` members:**

| Member | Description |
|--------|-------------|
| `attach(proc)` | Scans all committed readable memory regions for anchor pattern (640x480 as floats = `44800000 44400000`), follows pointer chain: anchor→ELO→API→Game base |
| `update(proc, state)` | Reads current game time (clock→framed_clock→double), beatmap info (bindable→working→info/hash/difficulty), and checks if in play via screen stack walk |
| `find_data_dir()` | Static: searches `%LOCALAPPDATA%\osu`, `%APPDATA%\osu`, `%LOCALAPPDATA%\osulazer\current` for the one with most files in `/files/` |
| `scan_pattern(data, size, base)` | Private: byte pattern scanner for anchor |

**Pointer chain for attach:**
```
Memory scan → anchor pattern (640x480 floats)
  → anchor - 0x24 = ExternalLinkOpener pointer
    → ELO + 536 = API access pointer
      → API + 784 = Game base pointer (m_game_base)
```

**Pointer chain for game state reading:**
```
m_game_base + 1232 → beatmap_clock → +528 → framed_clock_final → +48 → double time
m_game_base + 1104 → bindable → +0x20 → working_beatmap → +8 → map_info → +80 hash, +140 id, +24 difficulty
m_game_base + 1536 → screen_stack → +800 → stack → +0x10 count, +0x8 items array
  → last item → +1008 or +1264 → compare with m_game_base + 1080 for play state
```

---

### 3.6 `bm` — Beatmap Parser (`beatmap.h`)

| Symbol | Type | Description |
|--------|------|-------------|
| `bm::obj_type` | enum | `circle=1`, `slider=2`, `spinner=8` (bitmask flags) |
| `bm::hit_obj` | struct | Single hit object with timing, position, type, stacking, slider data |
| `bm::timing_pt` | struct | Timing point (offset, beat length, inherited flag) |
| `bm::beatmap_t` | struct | Parsed beatmap: CS, vector of objects, loaded flag, path |
| `bm::trim(string)` | fn | Whitespace trimmer |
| `bm::split_csv(string)` | fn | Splits comma-separated line |
| `bm::beat_len_at(tps, time)` | fn | Finds effective beat length at given time, handles inherited timing points |
| `bm::apply_stacking(objs)` | fn | Assigns stack index to objects at identical positions |
| `bm::parse(path, beatmap_t)` | fn | Full .osu parser: reads `[Difficulty]`, `[TimingPoints]`, `[HitObjects]` sections |

**`bm::hit_obj` fields:**

| Field | Description |
|-------|-------------|
| `start_ms` | Hit time in ms |
| `end_ms` | End time (slider end, spinner end, or start+100 for circles) |
| `x, y` | Position in osu! playfield coords (0-512, 0-384) |
| `type` | Bitmask: circle(1), slider(2), spinner(8) |
| `stack` | Stacking offset index |
| `curve` | Slider curve string |
| `slider_len` | Slider pixel length |
| `slider_rep` | Slider repeat count |

**Slider end time calculation:**
```
one_lap = (length / (slider_mult * 100)) * beat_length
end_ms = start_ms + ceil(one_lap * repetitions)
```

---

### 3.7 `relax` — Auto-Keypress Engine (`relax.h`)

| Symbol | Type | Description |
|--------|------|-------------|
| `relax::scheduled_t` | struct | Scheduled keypress: press_ms, release_ms, key VK, pressed/released state |
| `relax::state_t` | struct | Relax state: queue of scheduled presses, alternation state, key states |
| `relax::relax_config_t` | struct | Configuration subset for relax engine |
| `relax::bpm_from_interval(ms)` | fn | Converts ms interval to BPM |
| `relax::generate_hold(...)` | fn | Generates hold duration: Gaussian with skew for circles, slider-duration-based for sliders |
| `relax::schedule(state, cfg, map)` | fn | Schedules all upcoming hit objects into the queue with jitter and alternation |
| `relax::press_key(vk, down)` | fn | Sends keydown via `SendInput` with scan code |
| `relax::release_key(vk, down)` | fn | Sends keyup via `SendInput` |
| `relax::release_all(state)` | fn | Releases both K1 and K2 |
| `relax::flush(state, game_time)` | fn | Executes due presses/releases, purges completed entries |
| `relax::reset(state)` | fn | Releases all keys, clears queue, resets alternation |
| `relax::update(state, cfg, game_time, in_play, map, left_key, right_key)` | fn | Main entry: syncs on play start, purges stale entries, calls flush |

**Alternation logic:**
- If `singletap_mode=false`: always alternate K1/K2
- If `singletap_mode=true`: singletap unless BPM ≥ `bpm_alternate_threshold`, then force alternate

**Hold duration generation:**
- Sliders: `slider_duration ± Gaussian(0, 3)`, clamped to [15, slider_dur+20]
- Circles: `center + shaped_gaussian * spread + uniform(-2, +2)`, clamped to [floor, ceiling]
- Shaped Gaussian: `z + 0.3 * (z² - 1)` adds slight rightward skew

---

### 3.8 `pf` — Playfield Projection (`playfield.h`)

| Symbol | Type | Description |
|--------|------|-------------|
| `pf::rect_t` | struct | Screen rectangle {l, t, r, b} |
| `pf::point_t` | struct | Screen point {x, y} |
| `pf::enum_ctx` | struct | Context for window enumeration |
| `pf::enum_proc(hwnd, lp)` | callback | EnumWindows callback: finds osu! window by class/title, picks largest |
| `pf::find_window(pid)` | fn | Finds osu! window handle for given PID |
| `pf::get_client_rect(hwnd, out)` | fn | Gets client area in screen coordinates |
| `pf::to_screen(ox, oy, win, stack_idx, y_off)` | fn | Projects osu! coords (0-512, 0-384) to screen pixels with stacking offset |
| `pf::hit_radius(cs, win)` | fn | Calculates hit circle radius in screen pixels: `(54.4 - 4.48*CS) * scale` |

**Projection formula:**
```
playfield_height = window_height * 0.8
playfield_width  = playfield_height * (4/3)
scale = playfield_width / 512
offset_x = (window_width - playfield_width) / 2
offset_y = (window_height - playfield_height) / 2
screen_x = win_left + offset_x + osu_x * scale + stack_offset
screen_y = win_top  + offset_y + osu_y * scale + stack_offset + 17
stack_offset = -stack_idx * 6 * scale
```

---

### 3.9 `human` — Cursor Movement (`human.h`)

| Symbol | Type | Description |
|--------|------|-------------|
| `human::point_t` | struct | Float point {x, y} |
| `human::move_state_t` | struct | Movement interpolation state |
| `human::start_move(st, from_x, from_y, to_x, to_y, rng)` | fn | Initiates eased cursor movement, duration = `clamp(distance * 1.5, 20, 150)ms` |
| `human::update(st)` | fn | Advances movement by 8ms tick, applies ease-in-ease-out (`t²(3-2t)`), adds ±0.5px jitter, calls `SetCursorPos` |
| `human::snap(x, y)` | fn | Instant cursor teleport via `SetCursorPos` |

---

### 3.10 `aim` — Aim Assist (`aim.h`)

| Symbol | Type | Description |
|--------|------|-------------|
| `aim::target_t` | struct | Current aim target: screen position, hit radius, timing |
| `aim::noise_t` | struct | Correlated noise state: position + velocity for Brownian motion |
| `aim::state_t` | struct | Aim assist state: offsets, EMA smoothing, noise, RNG, QPC timing |
| `aim::len2(x, y)` | fn | Euclidean distance |
| `aim::angle_between(ax, ay, bx, by)` | fn | Angle between two 2D vectors in degrees |
| `aim::qpc_now()` | fn | QueryPerformanceCounter wrapper |
| `aim::qpc_freq()` | fn | Cached QPC frequency |
| `aim::qpc_dt_ms(prev)` | fn | Milliseconds since prev QPC timestamp |
| `aim::update_noise(n, dt_s, rng, gauss, intensity)` | fn | Brownian motion with mean reversion (k=120) and damping (0.88), produces 8-12Hz human tremor |
| `aim::find_target(map, cur_time, win, cs)` | fn | Finds nearest upcoming hit object, projects to screen coords |
| `aim::apply(cfg, st, tgt, raw_x, raw_y, out_dx, out_dy)` | fn | Main aim logic: time-blended pull toward target with EMA smoothing, angle gate, correlated noise |
| `aim::nudge_cursor(dx, dy)` | fn | Applies small cursor offset via `SetCursorPos` |

**Aim assist algorithm (in `apply`):**
1. Compute high-precision dt via QPC
2. Track user mouse movement (dx, dy)
3. If no valid target: decay offsets toward zero
4. If target exists but outside timing window: decay
5. **Angle gate:** if user is already moving toward target (within cone), don't assist (lets player aim naturally)
6. **Time-blended pull:** strength ramps from `blend_early` to `blend_late` as hit time approaches
7. EMA smoothing of pull signal
8. Blend offset toward smoothed pull
9. Add correlated noise (Brownian tremor)
10. Cap per-step offset at `max_step_px`

---

## 4. Main Loop Data Flow

```
main()
  ├── Hide console window
  ├── Init debug logger
  ├── Init config reloader
  └── Main loop (infinite):
      │
      ├── [Insert key?] → toggle paused, release all keys
      ├── [2s elapsed?] → poll config reloader
      │
      ├── [Process not attached?]
      │   ├── find_pid("osu!.exe") → PID
      │   ├── c_process::open(pid) → handle
      │   ├── c_lazer::attach(proc) → scan memory for anchor → game_base
      │   └── find_data_dir() → data_dir
      │
      └── tick(ctx):
          ├── c_lazer::update(proc, state)
          │   ├── Read clock → cur_time
          │   ├── Read bindable → beatmap hash, map_id, set_id, difficulty
          │   └── Walk screen stack → in_play
          │
          ├── [was_play && !in_play?] → reset_map (clear beatmap, reset relax)
          │
          ├── [!in_play || !enabled || paused?] → return
          ├── [!foreground?] → return
          │
          ├── ensure_beatmap(ctx)
          │   ├── Build signature: "map_id|set_id|hash|version"
          │   ├── [Same as last?] → return cached
          │   ├── find_lazer_beatmap(data_dir, hash) → path
          │   │   └── Try files/<h[0]>/hash, files/<h[0:2]>/hash
          │   ├── [Not found?] → find_by_id(data_dir, map_id)
          │   │   └── Recursively scan files/, read first 256 lines looking for BeatmapID
          │   └── bm::parse(path, map) → parse .osu file
          │
          └── relax::update(rx, cfg, cur_time, in_play, map, left_key, right_key)
              ├── [!synced or time rewind?] → reset + schedule all objects
              ├── Purge stale entries (>50ms late)
              └── flush():
                  ├── Release keys past release_ms
                  ├── Press keys past press_ms (release other key first if alternating)
                  └── Purge completed entries
```

---

## 5. Key Injection Mechanism

Keys are injected via Win32 `SendInput` with **scan codes** (not just virtual keys):

```cpp
INPUT in{};
in.type = INPUT_KEYBOARD;
in.ki.wVk = vk;                              // Virtual key code
in.ki.wScan = MapVirtualKeyA(vk, 0);         // Hardware scan code
in.ki.dwFlags = KEYEVENTF_SCANCODE;          // Use scan code (more reliable)
in.ki.dwExtraInfo = 0;                       // No extra info (appears hardware-generated)
SendInput(1, &in, sizeof(INPUT));
```

Key release adds `KEYEVENTF_KEYUP` flag. The `dwExtraInfo = 0` makes injected input appear as hardware keystrokes (software-injected input normally has a nonzero extra info field).

---

## 6. Build System (`build.bat`)

- **Compiler:** MSVC (cl.exe) from VS 2022 Community
- **Standard:** C++20
- **Optimizations:** `/O2` (speed), `/GL` (whole program), `/LTCG` (link-time code gen), `/OPT:REF /OPT:ICF` (dead code elimination)
- **CRT:** `/MT` (static linking, no MSVCRT dependency)
- **Security:** `/GS-` (disabled security cookies — removes cookie strings from binary)
- **Output:** `AppHelper.exe` (console subsystem)
- **Libraries:** user32, kernel32, advapi32, shlwapi, shell32, ole32
- **Cleanup:** Deletes `.obj` and `.pdb` files after build

---

## 7. Memory Offset Table (osu!lazer 2026.518.0)

| Field | Offset | Chain |
|-------|--------|-------|
| `ext_link_opener_api` | 536 | ExternalLinkOpener → API |
| `api_access_game` | 784 | API → Game |
| `game_beatmap_clock` | 1232 | Game → clock bindable |
| `game_beatmap` | 1104 | Game → beatmap bindable |
| `game_api` | 1080 | Game → API reference |
| `game_screen_stack` | 1536 | Game → screen stack |
| `screen_stack_stack` | 800 | ScreenStack → internal stack |
| `framed_clock_final` | 528 | FramedClock → final source |
| `framed_clock_time` | 48 | FinalSource → double time |
| `working_map_info` | 8 | WorkingBeatmap → BeatmapInfo |
| `working_map_set_info` | 16 | WorkingBeatmap → BeatmapSetInfo |
| `map_info_online_id` | 140 | BeatmapInfo → online ID |
| `map_info_hash` | 80 | BeatmapInfo → hash (String) |
| `map_info_difficulty` | 24 | BeatmapInfo → difficulty name (String) |
| `set_info_online_id` | 48 | BeatmapSetInfo → online ID |
| `player_api` | 1008 | PlayerScreen → API |
| `submitting_player_api` | 1264 | PlayerScreen → submitting API |
| `player_drawable_rt` | 1112 | PlayerScreen → DrawableRuleset |
| `bindable_value` | 0x20 | Bindable<T> → Value |
| `array_first_elem` | 0x10 | List/array → first element |

---

## 8. Unused / Prepared Components

The following headers exist but are **not included in main.cpp**:

- **`playfield.h`** — Window finding and coordinate projection. Used by `aim.h`.
- **`human.h`** — Eased cursor movement with jitter. Standalone utility.
- **`aim.h`** — Full aim assist with correlated noise, EMA smoothing, angle gating. Depends on `playfield.h`, `beatmap.h`, `config.h`.

These appear to be implemented and ready for integration but are not wired into the main loop. The `aim::apply` function references `cfg.strength`, `cfg.smooth_k`, `cfg.timing_ms`, `cfg.cone_deg`, `cfg.dead_zone_px`, `cfg.blend_early`, `cfg.blend_late`, `cfg.max_step_px` — fields that do **not exist** in the current `cfg::settings_t`. This confirms aim assist is a planned/future feature requiring additional config fields.

---

## 9. Thread Safety

- **Single-threaded:** The entire application runs on one thread. The main loop is a simple `while(true)` with `Sleep()`.
- **Config reloader:** `reloader_t::poll()` reads file timestamps and re-parses; safe because it's called from the same thread.
- **Debug logger:** Has a `std::mutex` (prepared for multi-threading) but currently only called from the main thread.

---

## 10. Anti-Detection Measures

1. **String obfuscation** (`obf.h`) — All sensitive strings ("osu!.exe", "\\config.ini", "\\osu", class names) are XOR-encrypted at compile time
2. **Security cookies disabled** (`/GS-`) — Removes MSVC runtime strings
3. **Static CRT** (`/MT`) — No external MSVCRT dependency
4. **Read-only process access** — `OpenProcess` with minimal rights (`VM_READ | QUERY_INFORMATION`), no `VM_WRITE` or `PROCESS_ALL_ACCESS`
5. **Scan code injection** — `SendInput` with hardware scan codes and zero `dwExtraInfo`
6. **Hidden console** — `ShowWindow(GetConsoleWindow(), SW_HIDE)` on startup
7. **Process name** — Output binary named `AppHelper.exe` (benign-sounding)
