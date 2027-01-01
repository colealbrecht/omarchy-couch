# Omarchy Couch OS Implementation Plan

> **Target environment (verified):** Omarchy `4.6.3-1` (Arch Linux + Hyprland + Quickshell `omarchy-shell`), Lua Hyprland configs (`~/.config/hypr/*.lua`). Installed build/runtime toolchain: `cmake`, `g++`, `pkg-config`, `sdl2` (`2.32.74`), `libevdev` (`1.14.0`), `libudev` (`262`), `libsystemd` (`262`), `wpctl`, `pactl`, `hyprctl`, `wtype`, `steam`. `/dev/uinput` already grants `rw-` ACL access to the current user (`calbrecht`). `playerctl`, `evtest`, and `ydotool` are **not** installed and are **not** required.

## 1. Goals & Scope

Build a first-class Omarchy Couch OS experience combining:

1. **Omarchy Shell Plugin (`calbrecht.couch`)** — installed at `~/.config/omarchy/plugins/calbrecht.couch/` with `kinds: ["service", "overlay", "bar-widget"]`, following Omarchy's theme, motion, i18n, and `PlainText` safety rules.
2. **C++ Input Companion Daemon (`omarchy-couchd`)** — built from a separate repo/source tree (recommended: `~/Work/omarchy-couch/`), installed to `~/.local/bin/omarchy-couchd`, managed by a systemd user service (`omarchy-couchd.service`), using **SDL2 + libevdev/libudev + Linux `uinput`** for low-latency handling of:
   - **Bluetooth game controllers** (Xbox, PlayStation DualSense/DualShock 4, 8BitDo, Nintendo Switch Pro, generic SDL2-mapped gamepads).
   - **Bluetooth TV/media remotes** (HID keyboard + consumer-control remotes with D-pad, OK/Enter, Back, Home, volume, mute, play/pause, skip).
3. **Five integrated features:**
   - **10-foot Couch Home overlay** — fullscreen, controller/remote-driven grid/rail launcher for Steam Big Picture & installed games, streaming/web apps (YouTube, Netflix, Plex/Jellyfin, browser), local media & Omarchy apps (Omaview, Folio, custom pinned apps), Bluetooth pairing, audio/display quick switches, theme picker, and power actions (lock, suspend, reboot, shutdown).
   - **Global desktop control** — window/workspace switching, volume/mute, MPRIS media playback, lock/sleep, **pointer/scroll emulation** from analog stick or D-pad toggle, and hold-chord/Home-button summon.
   - **On-screen virtual keyboard (OSK)** — controller/remote-friendly grid keyboard (with shift, symbols, predictive/quick keys like `.com`, space, backspace, enter, close) injecting text via `uinput` or `wtype`.
   - **Reversible Couch Mode** — single toggle that snapshots and applies larger text scaling, `idle` keep-awake override, optional bar/dock hide, and restores exact previous values on exit (including crash/restart recovery).
   - **Display & audio profile switching** — optional configured TV/HDMI monitor profile (mode/scale/focus) and PipeWire audio sink swap on Couch Mode entry, restored cleanly on exit.
4. **Activation ergonomics** — on-demand toggle via Hyprland hotkey, bar widget click, or controller Home/Guide (or remote Home) button, plus an **optional auto-prompt notification/toast** when a paired controller/remote connects while in desktop mode.

### Explicit Non-Goals
- No Game Vibes / retro emulator hub integration in v1.
- No edits to `/usr/share/omarchy/`.
- No symlinks inside `~/.config/omarchy/plugins/calbrecht.couch/` (rejected by `omarchy plugin validate`).
- No `playerctl`, `ydotool`, or `evtest` runtime dependencies.
- No persistent modification of Hyprland config files except appending one documented `o.bind` snippet in `~/.config/hypr/bindings.lua` (with backup first).

---

## 2. Verified Omarchy 4.6.3-1 Constraints (Read Before Coding)

Claude must respect these exact behaviors observed in `/usr/share/omarchy/shell/`:

1. **Multi-kind plugin routing (`shell.qml`):**
   - A plugin declaring `"kinds": ["service", "overlay", "bar-widget"]` mounts its `service` at startup, owns its `overlay` via the panel loader (`keepLoaded: true` keeps transitions instant and preserves state), and mounts its `bar-widget` in the bar.
   - `isBarWidgetPanelPlugin()` returns `false` when `overlay` is present, so `omarchy-shell shell toggle calbrecht.couch` and `summon calbrecht.couch <json>` route to the **overlay**.
2. **Third-party `PluginShellApi` scoping (`PluginShellApi.qml`):**
   - `summon`, `hide`, `toggle`, and `isPluginOpen` are scoped to `calbrecht.couch` only.
   - `firstPartyServiceFor()` is **not** exposed to third-party plugins (returns `null`).
   - Therefore, control system features via **Quickshell native services** (`Quickshell.Services.Mpris`, `Quickshell.Services.Pipewire`, `Quickshell.Bluetooth`) and/or **documented Omarchy CLI commands** (`omarchy bluetooth ... --json`, `omarchy audio output ...`, `omarchy display text size ...`, `omarchy hyprland monitor ...`, `omarchy toggle ...`, `omarchy bar ...`, `omarchy dock ...`, `omarchy launch ...`, `omarchy system ...`).
   - For OS-level OSD feedback, shell out to `omarchy-shell shell summon omarchy.osd '<json>'` or `omarchy notification-send` (sanitizing dynamic text first).
3. **Device permissions check:**
   - `/dev/uinput` has `user:calbrecht:rw-` ACL today.
   - `/dev/input/event*` is `root:input 0660`, and `calbrecht` is **not** in the `input` group.
   - **Important:** Do not silently assume `event*` is readable! During setup, include a udev rule (preferred: narrow `TAG+="uaccess"` rule for gamepad/remote devices, or documenting adding the user to `input` group) plus a clear preflight check in `omarchy-couchd` and the setup script. (Note: SDL2 uses `evdev` / `hidraw` under Linux, so it also needs read access to the device node.)
4. **Manifest & UI safety:**
   - `schemaVersion` must be JSON integer `1`.
   - Required fields: `id`, `name`, `version`, `kinds`, `entryPoints`.
   - No symlinks anywhere under the plugin directory.
   - Use `textFormat: Text.PlainText` (create a local `PlainText.qml` wrapper) for all text elements; treat Bluetooth device names, MPRIS titles, desktop entry names, and daemon JSON payloads as untrusted.
   - Use `Style.duration(ms)` and `Style.easeOut` / `Easing.OutCubic` (≤300ms, never scale from 0; start at 0.95–0.97 + opacity 0).
   - Ship translations in `i18n/en.json` using `Commons.Translations` with `%1` placeholders and CLDR plural entries where needed.
   - Use `ShellIpc` (from `qs.Commons`) for any IPC handler so multi-monitor bar instances never emit duplicate-handler warnings.

---

## 3. Architecture Overview

```mermaid
flowchart LR
    BT["Bluetooth Controller / TV Remote"] --> Kernel["Linux Kernel (evdev / hidraw / uinput)"]
    Kernel --> Daemon["omarchy-couchd (C++: SDL2 + libevdev + libudev)"]
    Daemon -->|"/dev/uinput virtual mouse & keyboard"| Hypr["Hyprland (Wayland Compositor)"]
    Daemon -->|"Unix socket JSON-lines ($XDG_RUNTIME_DIR/omarchy-couchd.sock)"| Service["calbrecht.couch / Service.qml"]
    Service -->|"setMode / grab / config / OSK emit"| Daemon
    Service --> Overlay["Overlay.qml (10-ft Home + OSK + Quick Settings + BT Pair)"]
    Service --> Bar["BarWidget.qml (status icon + popup toggle)"]
    Service -->|"MPRIS / PipeWire / Omarchy CLI"| Sys["Omarchy System (audio, display, scaling, idle, bar, dock, power)"]
```

### Why Unix Domain Socket (Not Shelling Out Per Input Event)
- `omarchy-couchd` opens `$XDG_RUNTIME_DIR/omarchy-couchd.sock` (mode `0600`, same-user only) and speaks newline-delimited JSON (NDJSON).
- Button presses, analog stick ticks, and device connect/disconnect events stream straight into `Service.qml` with sub-5ms latency and zero fork/exec overhead.
- If `omarchy-shell` restarts, the daemon keeps running and accepts reconnection; on reconnect, `Service.qml` sends `get_state` and syncs the active input mode (`desktop`, `couch_ui`, `osk`, `pointer`, `passthrough`).
- For fallback/manual scripting and Hyprland keybinds, `omarchy-couchd --ctl <cmd>` or `omarchy-shell shell toggle calbrecht.couch` works cleanly.

---

## 4. Repository & Installed File Layout

### Source Repo: `~/Work/omarchy-couch/`

```text
omarchy-couch/
├── CMakeLists.txt
├── README.md
├── daemon/
│   ├── src/
│   │   ├── main.cpp
│   │   ├── Daemon.hpp / .cpp              # Main loop (poll/epoll), mode state machine
│   │   ├── Config.hpp / .cpp              # JSON config (~/.config/omarchy-couch/config.json)
│   │   ├── InputManager.hpp / .cpp        # SDL2 gamecontroller + libevdev/libudev remote hotplug
│   │   ├── RemoteClassifier.hpp / .cpp    # Distinguishes remotes/keyboards vs primary desk keyboard
│   │   ├── UinputEmitter.hpp / .cpp       # Virtual keyboard + relative pointer + scroll wheel
│   │   ├── PointerController.hpp / .cpp   # Deadzone, response curve, accel, stick scroll
│   │   ├── ActionRouter.hpp / .cpp        # Mode-aware mapping -> uinput / IPC event
│   │   ├── IpcServer.hpp / .cpp           # $XDG_RUNTIME_DIR/omarchy-couchd.sock NDJSON server
│   │   └── Log.hpp                        # Structured stderr/journald logging
│   └── tests/
│       ├── test_pointer_controller.cpp
│       ├── test_action_router.cpp
│       └── test_remote_classifier.cpp
├── plugin/                                # Copied (never symlinked) to ~/.config/omarchy/plugins/calbrecht.couch/
│   ├── manifest.json
│   ├── Service.qml                        # Socket client, Couch Mode state machine, snapshot/restore, CLI bridge
│   ├── Overlay.qml                        # OverlayWindow host for Home, OSK, Quick Settings, BT Pair, Auto-Prompt
│   ├── BarWidget.qml                      # Minimal status indicator (idle / controller count / Couch active)
│   ├── CouchModel.js                      # Pure JS helpers: config normalization, markup sanitizer, grid math
│   ├── components/
│   │   ├── PlainText.qml                  # Text with textFormat: Text.PlainText
│   │   ├── TileCard.qml                   # 10-foot focusable card (scale 1.0 -> 1.04, focus ring, icon/art)
│   │   ├── FocusRing.qml                  # Animated theme-matched highlight frame
│   │   ├── HomeView.qml                   # Rows: Continue/Now Playing, Games, Streaming, Apps, System
│   │   ├── VirtualKeyboard.qml            # Controller/remote grid OSK (QWERTY + symbols + quick domain keys)
│   │   ├── BluetoothPairView.qml          # Scan, pair, trust, connect, forget via `omarchy bluetooth --json`
│   │   ├── QuickSettingsView.qml          # Audio sink, display profile, text scale, keep-awake, theme, power
│   │   ├── PromptToast.qml                # Small bottom-right auto-prompt when device connects in desktop mode
│   │   └── InputHintBar.qml               # Glyph hints matching active device type (Xbox / PS / Remote)
│   └── i18n/
│       └── en.json
├── packaging/
│   ├── omarchy-couchd.service             # systemd --user unit
│   ├── 70-omarchy-couch-input.rules       # udev rule for BT gamepads/remotes (uaccess) + /dev/uinput
│   └── install.sh                         # Builds daemon, installs binary/unit/plugin, runs validation
└── tests/
    └── plugin/
        └── test_couch_model.mjs           # Unit tests for CouchModel.js (sanitization, bounds, grid nav)
```

### Installed Locations (User-Owned, Survive Omarchy Updates)
- `~/.local/bin/omarchy-couchd`
- `~/.config/systemd/user/omarchy-couchd.service`
- `~/.config/omarchy/plugins/calbrecht.couch/` (plain copied files, **no symlinks**)
- `~/.config/omarchy-couch/config.json` (user settings: profiles, pinned apps, device allowlist/profiles, auto-prompt toggle)
- `~/.local/state/omarchy-couch/snapshot.json` (active pre-Couch snapshot for guaranteed crash/reboot recovery)
- Optional: `/etc/udev/rules.d/70-omarchy-couch-input.rules` (installed explicitly via `sudo` in an interactive terminal or `pkexec` with an Omarchy polkit reason).

---

## 5. Input Architecture & Mode State Machine (`omarchy-couchd`)

### Device Handling Strategy

1. **Game Controllers (via SDL2 `GameController` API):**
   - Initialize with `SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK | SDL_INIT_EVENTS` and `SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1` (headless/no video window).
   - Automatically recognizes Xbox, DualShock 4, DualSense, Switch Pro, 8BitDo, and generic controllers with standardized layout (`A/B/X/Y`, `DPAD_*`, `LB/RB`, `LT/RT`, `BACK/START/GUIDE`, `LEFTX/LEFTY`, `RIGHTX/RIGHTY`, `L3/R3`).
   - Supports hotplug (`SDL_CONTROLLERDEVICEADDED` / `REMOVED`), device battery level (if reported), and controller glyph family (`xbox`, `playstation`, `nintendo`, `generic`) sent to the UI.
   - Use **SDL2 rumble** (`SDL_GameControllerRumble`) optionally for subtle tactile feedback on Home/Couch Mode entry (short 40ms pulse, configurable off).
2. **Bluetooth TV/Media Remotes (via `libudev` + `libevdev`):**
   - Enumerate and monitor `input` subsystem add/remove events via `libudev`.
   - **Critical safety guard (`RemoteClassifier`):** Never grab the user's primary desk keyboard or mouse! Classify a device as a Couch remote only if:
     - It matches a **user-configured device address/name/bustype** (preferred — users can mark any paired BT device as a "Couch Remote" right inside the plugin's Bluetooth view), **OR**
     - It is a Bluetooth device (`BUS_BLUETOOTH`) with remote/consumer-control capabilities (`KEY_HOMEPAGE`/`KEY_HOME`, `KEY_BACK`/`KEY_EXIT`, `KEY_PLAYPAUSE`, `KEY_VOLUMEUP`, `KEY_MENU`, etc.) and **not** a full alphanumeric keyboard unless explicitly opted in.
   - Use `libevdev_grab(dev, LIBEVDEV_GRAB)` **only** while in `couch_ui` / `osk` / `pointer` modes (or for explicitly intercepted Home/Guide keys), and **always release the grab immediately** on exit, pause, `passthrough` mode, `SIGTERM`, or `SIGINT` so the user is never locked out of input.
3. **Virtual Output Device (`UinputEmitter`):**
   - Create one virtual device (`omarchy-couch-virtual`) exposing:
     - Relative pointer (`EV_REL`: `REL_X`, `REL_Y`, `REL_WHEEL`, `REL_HWHEEL`, plus `BTN_LEFT`, `BTN_RIGHT`, `BTN_MIDDLE`).
     - Keyboard keys (`EV_KEY`: navigation arrows, `Enter`, `Escape`, `Tab`, `Backspace`, `Space`, modifier chords, media keys, common ASCII keys) for desktop shortcuts and OSK fallback.
   - For arbitrary Unicode / non-US text typed via OSK, call `wtype` from `Service.qml` when available, with `uinput` keycodes as the primary low-latency path for ASCII & navigation keys.

### Five Input Modes

| Mode | When Active | Controller Behavior | Remote Behavior |
|---|---|---|---|
| `desktop` | Normal desktop (Couch overlay closed) | Only **Guide/Home** (tap = toggle Couch Home, hold = toggle Pointer Mode) and optional chord (**Guide + LB/RB** = workspace prev/next, **Guide + D-pad Up/Down** = volume) are acted on; **games receive full raw controller input**. | Pass through normal media/volume keys; Home/Menu button summons Couch Home. |
| `couch_ui` | Couch Home / Quick Settings / BT Pair open | D-pad & left stick → `nav` events (with repeat); A → `accept`; B → `back`; X → `context`/pin; Y → `search`/OSK; LB/RB → tab/row jump; Start → Quick Settings; Guide → close/toggle. | Arrows → `nav`; OK → `accept`; Back → `back`; Menu → Quick Settings; Play/Pause/Vol pass to MPRIS/PipeWire. |
| `osk` | Virtual keyboard visible | D-pad/stick move key cursor; A types; X backspace; Y space; LB/RB shift/symbols; Start submits (Enter); B closes OSK. | Same mapped to arrows/OK/Back/Vol. |
| `pointer` | User toggled cursor mode on desktop | Left stick moves cursor (deadzone + cubic curve + accel); Right stick scrolls; A left-click; B right-click; X middle-click; LB/RB workspace prev/next; LT/RT fine/fast speed modifier; Y opens OSK; Guide exits. | D-pad moves cursor with acceleration; OK left-click; Back right-click; Vol unchanged. |
| `passthrough` | User launched a game (e.g. Steam Big Picture) | Zero interception except **Guide long-press (1.5s)** or emergency combo (`Back+Start+Guide`) to bring back Couch overlay. | Minimal Home hold to return to Couch Home. |

> **Anti-double-input rule:** When a fullscreen game (or Steam Big Picture) is focused, `Service.qml` checks Hyprland active window class (`hyprctl activewindow -j`) and automatically transitions to `passthrough` mode until the user exits the game or holds Guide/Home.

---

## 6. IPC Protocol Specification

Socket path: `$XDG_RUNTIME_DIR/omarchy-couchd.sock` (permissions `0600`). Framing: one UTF-8 JSON object per line (`\n`), max line length `8192` bytes.

### Daemon → Plugin Events
```json
{"type":"device_added","id":"bt:aa:bb:cc:dd:ee:ff","kind":"gamepad","name":"Xbox Wireless Controller","family":"xbox","battery":82}
{"type":"device_removed","id":"bt:aa:bb:cc:dd:ee:ff"}
{"type":"input","deviceId":"bt:aa:bb:cc:dd:ee:ff","action":"nav_right","repeat":false}
{"type":"input","deviceId":"bt:aa:bb:cc:dd:ee:ff","action":"accept","repeat":false}
{"type":"mode_changed","mode":"pointer","reason":"guide_hold"}
{"type":"state","mode":"desktop","devices":[...],"grabActive":false}
{"type":"error","code":"evdev_permission_denied","message":"..."}
```

### Plugin → Daemon Commands
```json
{"cmd":"get_state"}
{"cmd":"set_mode","mode":"couch_ui"}
{"cmd":"reload_config"}
{"cmd":"rumble","deviceId":"*","weak":0.25,"strong":0.0,"durationMs":40}
{"cmd":"emit_key","key":"Enter"}
{"cmd":"emit_text","text":"youtube.com"}
{"cmd":"classify_device","id":"bt:aa:bb:cc:dd:ee:ff","role":"remote"}
{"cmd":"ping"}
```

> **Note:** `omarchy-couchd` validates every incoming command strictly (known `cmd`, enum-checked `mode`, bounded string lengths for `emit_text`, max 256 bytes per call) and never invokes a shell.

---

## 7. Couch Mode Snapshot & Reversible Apply (`Service.qml`)

Entering Couch Mode writes `~/.local/state/omarchy-couch/snapshot.json` **before** changing anything:

```json
{
  "active": true,
  "enteredAt": "2027-01-01T21:00:00Z",
  "previousTextSize": 11,
  "previousBarHidden": false,
  "previousDockVisibility": "first-app",
  "previousStayAwake": false,
  "previousAudioSink": "alsa_output.pci-0000_00_1f.3.analog-stereo",
  "previousMonitorSettings": [
    { "name": "DP-1", "resolution": "2560x1440", "scale": 1.0 }
  ]
}
```

### Apply Sequence (only runs configured actions)
1. **Text scaling:** `omarchy display text size <configuredSize>` (e.g. `14`–`16`).
2. **Keep-awake:** `omarchy toggle idle stay-awake` (check current state first via `omarchy debug idle` or saved state so it's idempotent!).
3. **Bar / Dock:** optional `omarchy toggle bar on` (hides bar) / `omarchy dock visibility hidden`.
4. **Audio sink:** `omarchy audio output set default <configuredSink>` (verified present via `pactl list short sinks` first; skip gracefully with a toast if missing).
5. **Display / TV profile:** `omarchy hyprland monitor ...` for configured monitor(s) if connected; check `hyprctl monitors -j` before applying so an unplugged TV never breaks the active display!
6. **Daemon mode:** send `{"cmd":"set_mode","mode":"couch_ui"}` and open `Overlay.qml`.

### Exit / Crash Recovery Sequence
- Exiting Couch Mode reads `snapshot.json`, restores each field in reverse order, verifies commands succeed, removes `active: true` from `snapshot.json`, and returns daemon to `desktop`.
- On shell startup, if `snapshot.json` has `"active": true` from an unexpected crash/reboot while Couch Mode is not intentionally active, show a one-click toast/prompt offering to **Restore Desktop Settings** (or auto-restore if configured).
- **Important:** Do **not** overwrite `~/.config/hypr/monitors.lua` destructively; use `omarchy hyprland monitor` / `hyprctl keyword` runtime changes so a reboot always falls back safely if desired.

---

## 8. Plugin UI Design (`calbrecht.couch`)

Follow Omarchy's visual tokens (`Commons.Color`, `Style.font`, `Style.space()`, `Style.duration()`, `Style.easeOut`) so Couch OS matches the active Omarchy theme seamlessly.

### `manifest.json`
```json
{
  "schemaVersion": 1,
  "id": "calbrecht.couch",
  "name": "Couch OS",
  "version": "0.1.0",
  "author": "calbrecht",
  "description": "10-foot Couch OS launcher, virtual keyboard, and Bluetooth controller/remote support",
  "kinds": ["service", "overlay", "bar-widget"],
  "keepLoaded": true,
  "entryPoints": {
    "service": "Service.qml",
    "overlay": "Overlay.qml",
    "barWidget": "BarWidget.qml"
  },
  "barWidget": {
    "displayName": "Couch OS",
    "description": "Toggle Couch Mode and show connected controllers/remotes",
    "category": "System",
    "allowMultiple": false,
    "defaultSection": "right"
  }
}
```

### Views inside `Overlay.qml` (`OverlayWindow`)
1. **`HomeView.qml`** — horizontal scrolling rails optimized for 10-foot viewing (large readable cards, crisp focus ring, subtle scale `1.0 -> 1.04`, background dim scrim + optional subtle wallpaper blur):
   - **Now Playing / Resume** (live from `Quickshell.Services.Mpris`: art, title, artist, play/pause/skip).
   - **Games** (Steam Big Picture via `steam -tenfoot` or `steam steam://open/bigpicture`, plus user-pinned game launchers).
   - **Streaming & Web** (YouTube, Netflix, Plex/Jellyfin, Browser — launched via `omarchy launch or focus webapp` / `omarchy launch browser`).
   - **Local & Apps** (Omaview, Folio, custom pinned desktop entries from `config.json`).
   - **System** (Quick Settings, Bluetooth Pairing, Virtual Keyboard, Pointer Mode, Theme Switcher, Exit Couch Mode, Lock, Suspend, Reboot, Shutdown — power actions use a confirm step!).
2. **`VirtualKeyboard.qml`** — floating bottom-docked glass panel that works **both** inside Couch Home and over any desktop app (like browser URL bars or game logins):
   - Layers: lowercase, uppercase, numbers/symbols, quick couch tokens (`https://`, `.com`, `.tv`, `@`, `www.`).
   - Live text preview buffer (optional "send directly" mode vs "compose then Enter" mode).
   - Visual glyph hints synced to active controller family (`A Type · X Backspace · Y Space · Start Enter · B Close`).
3. **`BluetoothPairView.qml`** — wraps `omarchy bluetooth ... --json` cleanly (no raw `bluetoothctl` scraping):
   - Shows paired/connected devices with battery + role selector (**Ignore / Gamepad / Couch Remote**).
   - One-press **Scan** (10s timeout), **Pair & Trust & Connect**, **Disconnect**, **Forget**.
   - Sanitize every device name through `CouchModel.sanitizeText()` and render via `PlainText.qml`.
4. **`QuickSettingsView.qml`** — large slider/toggle cards:
   - Volume slider + mute (`Pipewire` / `omarchy audio output volume`).
   - Audio output sink picker (`pactl -f json list sinks` or `wpctl` + `omarchy audio output set default`).
   - Display/TV profile picker (from `config.json` + detected `hyprctl monitors -j`).
   - Text size stepper (`omarchy display text size`).
   - Keep-awake toggle & Bar/Dock visibility toggle.
   - Auto-prompt on device connect toggle & Rumble toggle.
   - Theme switcher shortcut (`omarchy-shell shell summon omarchy.image-picker ...` or `omarchy theme set`).
5. **`PromptToast.qml`** — compact corner overlay triggered when a paired controller/remote connects in `desktop` mode (auto-dismisses after 10s, accept with Guide/OK or ignore).
6. **`BarWidget.qml`** — shows Nerd Font gamepad icon (verify exact `md-` glyph via `glyphnames.json`), optional connected-device count dot, highlights in active/urgent color when Couch Mode is on. Left click toggles Couch Home; right click opens quick mode popup (Pointer Mode / OSK / Exit Couch Mode).

### Shell IPC Target (`ShellIpc` inside `Service.qml`)
Target name: `couch` (check no collision with built-in targets first):
- `toggle`, `open`, `close`
- `enterCouchMode`, `exitCouchMode`
- `togglePointer`, `toggleOsk`
- `openBluetooth`

---

## 9. Security, Privacy & Reliability Guardrails

- **No command injection:** Never build shell command strings by interpolating device names, URLs, window titles, or IPC text. Use argv arrays (`Process { command: [...] }`) everywhere in QML, and strict enum/length validation in C++.
- **Untrusted text:** Every dynamic string rendered in QML uses `PlainText.qml` (`textFormat: Text.PlainText`). Any dynamic string passed to `omarchy.osd` or desktop notifications is stripped of HTML/markup tags first via `CouchModel.stripMarkup()` (with unit tests for `<img src=...>`, `<script>`, etc.).
- **Local socket security:** `$XDG_RUNTIME_DIR/omarchy-couchd.sock` created with `umask 077` / `chmod 0600`.
- **Fail-safe ungrab:** Daemon installs signal handlers (`SIGINT`, `SIGTERM`) and an RAII guard around `libevdev_grab()` so grabs never strand keyboard/mouse input.
- **No accidental primary-keyboard hijack:** Explicit opt-in role assignment in `config.json` for non-obvious HID devices; desk keyboards are never grabbed automatically.
- **Resource hygiene:** Zero polling timers while idle (socket uses `QLocalSocket` or async process/pipe I/O; BT scan runs only when user clicks Scan; daemon uses `poll()` blocking wait with zero busy-spin).
- **Power safety:** Reboot/Shutdown tiles require an explicit confirmation dialog (defaulting focus to Cancel).

---

## 10. Phased Implementation Plan for Claude

Execute in small, verifiable phases. Do not skip verification gates between phases.

### Phase 1: Scaffold & C++ Daemon Core (`omarchy-couchd`)
1. Create `~/Work/omarchy-couch/` with `CMakeLists.txt` (linking `SDL2`, `libevdev`, `libudev`, `Threads`, optional `gtest`/minimal custom test runner).
2. Implement `Config`, `Log`, `PointerController`, `ActionRouter`, `RemoteClassifier`, `UinputEmitter`, `IpcServer`, and `Daemon`.
3. Add unit tests for:
   - `PointerController` (deadzone, curve, acceleration, scroll accumulation, clamping).
   - `ActionRouter` (all 5 modes, Guide tap vs hold, emergency passthrough exit chord).
   - `RemoteClassifier` (primary desk keyboard rejected, BT remote accepted, explicit role override respected).
4. **Gate:** `cmake -B build && cmake --build build && ctest --test-dir build --output-on-failure` passes. Test `--dry-run` / `--list-devices` shows live input devices without needing grabs.

### Phase 2: Permissions, Systemd Unit & Live Input Smoke Test
1. Create `packaging/70-omarchy-couch-input.rules` (narrow `uaccess` rule for `ID_INPUT_JOYSTICK` / Bluetooth HID remotes) and `packaging/omarchy-couchd.service`.
2. Add preflight checks in `omarchy-couchd` emitting clear JSON errors (`evdev_permission_denied`, `uinput_unavailable`) instead of crashing silently.
3. Verify with a live Bluetooth controller or remote (or `uinput`/mock event test if no hardware is paired during development) that NDJSON events stream cleanly on `$XDG_RUNTIME_DIR/omarchy-couchd.sock`.
4. **Gate:** `systemctl --user status omarchy-couchd` is active/clean with low idle CPU (~0%) and zero grab leaks on `systemctl --user stop omarchy-couchd`.

### Phase 3: Omarchy Shell Plugin Skeleton & Service Bridge
1. Build `plugin/manifest.json`, `plugin/CouchModel.js`, `plugin/components/PlainText.qml`, `plugin/i18n/en.json`, `plugin/BarWidget.qml`, and `plugin/Service.qml`.
2. Note on `QLocalSocket` availability in Quickshell: verify during implementation whether `QtNetwork` / `QLocalSocket` is importable in this Quickshell build. **Fallback if `QLocalSocket` isn't exposed in QML:** run a tiny `socat`/`nc -U` bridge via Quickshell `Process` (with `stdinEnabled: true` and `SplitParser`) or add a `--stdio` mode to `omarchy-couchd` (cleanest fallback — zero extra deps!).
3. Add unit tests in `tests/plugin/test_couch_model.mjs` covering markup sanitization, config defaults/clamping, and 2D grid navigation math.
4. Copy `plugin/` to `~/.config/omarchy/plugins/calbrecht.couch/` (no symlinks!).
5. **Gate:**
   - `omarchy plugin validate ~/.config/omarchy/plugins/calbrecht.couch` exits `0`.
   - `omarchy agent look plugin ~/.config/omarchy/plugins/calbrecht.couch` renders cleanly with zero QML errors (also test `--set couchActive=true --set deviceCount=2`).
   - `omarchy bar put calbrecht.couch --section right` mounts cleanly.

### Phase 4: 10-Foot Couch Home Overlay & App Launchers
1. Implement `Overlay.qml`, `TileCard.qml`, `FocusRing.qml`, `InputHintBar.qml`, and `HomeView.qml`.
2. Wire MPRIS "Now Playing" strip (`Quickshell.Services.Mpris`), Steam Big Picture detection/launch, streaming web apps (`omarchy launch or focus webapp`), Omaview/Folio, and custom pinned apps from `config.json`.
3. Add smooth `Style.duration()` animations (180ms in / 120ms out, scale 0.97→1.0), RTL-aware `Util.readingKey()` handling, and full keyboard fallback (Arrow/Enter/Esc) so the overlay is easily testable without hardware.
4. Wire automatic `passthrough` mode transition when fullscreen game / Steam Big Picture window gains focus via Hyprland event/polling check.
5. **Gate:** Summon with `omarchy-shell shell toggle calbrecht.couch`, navigate every rail with keyboard AND controller/remote, launch Steam/browser/Omaview, verify zero QML warnings in `journalctl --user -u omarchy-shell` (or shell logs).

### Phase 5: Virtual Keyboard, Bluetooth Pairing & Quick Settings
1. Implement `VirtualKeyboard.qml` supporting both Couch Home search/input and standalone overlay over any desktop app (`toggleOsk`). Inject ASCII/nav via daemon `emit_key`/`emit_text`, Unicode fallback via `wtype`.
2. Implement `BluetoothPairView.qml` backed by `omarchy bluetooth --json` (status, list, scan, pair, connect, disconnect, forget, trust) + role assignment stored in `config.json`.
3. Implement `QuickSettingsView.qml` (audio volume/sink, display profile, text size, keep-awake, bar/dock visibility, theme switcher, rumble/auto-prompt toggles, confirmed power controls).
4. **Gate:** Test pairing/listing flow, OSK typing into a terminal/browser URL bar, and markup-shaped mock Bluetooth device names (`<img src="x">`) render literally as plain text.

### Phase 6: Reversible Couch Mode, Profiles, Auto-Prompt & Keybinds
1. Implement snapshot/apply/restore in `Service.qml` (`~/.local/state/omarchy-couch/snapshot.json`) covering text scaling, idle keep-awake, bar/dock visibility, audio sink, and monitor profile.
2. Add startup recovery prompt if `snapshot.json` shows an unclean exit.
3. Implement `PromptToast.qml` triggered on `device_added` while in `desktop` mode (only when `autoPromptOnConnect: true`).
4. Back up `~/.config/hypr/bindings.lua` and add optional hotkey binding (e.g., `SUPER + SHIFT + C` → `omarchy-shell shell toggle calbrecht.couch`). Validate with `hyprctl reload && hyprctl configerrors`.
5. Run end-to-end verification matrix and finalize `README.md`.

---

## 11. Verification Checklist

- [ ] `cmake -B build && cmake --build build && ctest --test-dir build --output-on-failure` passes.
- [ ] `node --test tests/plugin/test_couch_model.mjs` passes (including markup-sanitization regression tests).
- [ ] `omarchy plugin validate ~/.config/omarchy/plugins/calbrecht.couch` passes with exit code `0`.
- [ ] `omarchy agent look plugin ~/.config/omarchy/plugins/calbrecht.couch` shows crisp icon, zero QML errors across default/active/connected states.
- [ ] `hyprctl configerrors` reports zero errors after adding the optional hotkey in `~/.config/hypr/bindings.lua`.
- [ ] Stopping/restarting `omarchy-couchd` never leaves keyboard/mouse grabbed and cleanly reconnects `Service.qml`.
- [ ] Entering and exiting Couch Mode restores exact previous text size, idle state, bar/dock visibility, audio sink, and monitor mode.
- [ ] Unplugged TV monitor or missing audio sink degrades gracefully with a toast (no stuck black screen or crash).
- [ ] Gamepad Guide tap opens Couch Home; Guide hold toggles Pointer Mode; fullscreen Steam Big Picture triggers `passthrough` mode cleanly.
- [ ] Bluetooth remote D-pad, OK, Back, Home, volume, and play/pause work in `couch_ui` and desktop modes without hijacking the primary desk keyboard.
- [ ] Power actions (Reboot / Shutdown) require explicit confirmation with focus defaulting to Cancel.

## 12. Key Assumptions & Open Choices for Claude

1. **Default hotkey:** Plan suggests `SUPER + SHIFT + C` — verify it doesn't collide with existing bindings via `omarchy menu keybindings --print` before adding it.
2. **Plugin IPC target:** Confirm `couch` isn't already claimed in `/usr/share/omarchy/shell/` before registering `ShellIpc { target: "couch" }`.
3. **Socket transport in QML:** Test `import QtNetwork` / `QLocalSocket` availability inside `omarchy-shell` first; if unavailable, use the clean `omarchy-couchd --stdio` bridge over Quickshell `Process`.
4. **Default streaming URLs:** Ship editable defaults in `config.json` (YouTube, Netflix, Plex/Jellyfin placeholder) without hardcoding personal server URLs or credentials.
5. **Udev rule installation:** Keep it explicit and user-confirmed (`sudo` in a visible terminal, or `pkexec` with an Omarchy polkit reason) so setup never escalates silently.
