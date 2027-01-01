# Omarchy Couch OS

Use an Omarchy desktop from the sofa with a game controller, a Bluetooth TV
remote, or a keyboard.

- **Couch Home**: a fullscreen launcher for games, streaming, apps and power.
- **Pointer Mode**: the controller as a mouse, on any window.
- **On-screen keyboard**: types into whatever has the focus.
- **TV settings**: bigger text, no bar, and the TV's picture and sound if you
  choose them. You turn them on and off from Couch Home, and turning them off
  puts your desktop back. Opening Couch Home doesn't change them. The code and
  commands call this Couch Mode.

## Install

You need `cmake`, `gcc`, `pkgconf`, `sdl2-compat`, `libevdev` and `json-c`. The
tests also need `gtest` and `nodejs`.

```bash
packaging/install.sh --bar --hotkey   # Widget on the bar, SUPER+ALT+C
packaging/install.sh --udev           # Only for Bluetooth remotes and PlayStation touchpads (sudo)
```

Run it again to update. `packaging/install.sh --uninstall` takes it out and
leaves your settings.

| What | Where |
| --- | --- |
| Daemon | `~/.local/bin/omarchy-couchd`, user service `omarchy-couchd` |
| Plugin | `~/.config/omarchy/plugins/calbrecht.couch` |
| Settings | `~/.config/omarchy-couch/config.json` |
| What turning TV settings off must put back | `~/.local/state/omarchy-couch/snapshot.json` |

## Controls

| | Controller | Keyboard |
| --- | --- | --- |
| Open Couch Home | Tap Guide / PS / Home | SUPER+ALT+C |
| Pointer Mode on or off | Hold Guide | From the bar menu |
| Move | D-pad or left stick | Arrows |
| Select, back | A, B | Enter, Esc |
| Pin an app | X | F3 |
| Search | Y | Type, or `/` for the on-screen keyboard |
| Quick Settings | Start | F2 |

Button names follow the controller in hand. While a game or Steam Big Picture is
fullscreen, every button belongs to it, a tap of Guide too. Hold Guide for about
1.5 seconds, or press it with Back and Start, to bring up Couch Home.

## Settings

Most are in Quick Settings. In `config.json` you can also add your own tiles:

```json
{
  "apps": {
    "games": [{ "name": "RetroArch", "command": ["retroarch", "--fullscreen"] }],
    "streaming": [{ "name": "Jellyfin", "url": "http://jellyfin.local:8096" }]
  }
}
```

A streaming entry with an empty `url` is hidden. Don't put passwords or tokens
in a URL here.

## Good to know

- **Steam also listens for the Guide button.** With Steam running, a tap opens
  Big Picture as well as Couch Home. To leave Guide to Couch OS, turn off the
  Guide button option in Steam's controller settings.
- **Other programs see the controller too**, in Pointer Mode as well, because
  Couch OS shares it rather than taking it over.
- **Sound only moves to an HDMI output that is live.** With the TV off,
  the sound stays where it is and a message says so.
- **Terminals keep their text size** until they are reopened.
- **If the session ends with TV settings on**, the next one offers to restore your
  desktop.

## Troubleshooting

```bash
omarchy-shell couch status                # What the plugin thinks is going on
journalctl --user -u omarchy-couchd       # Daemon log
omarchy-couchd --list-devices             # Every input device, and why it is or isn't used
```

After editing the plugin's `Service.qml`, run the installer: the shell keeps the
old service until it restarts.

## Development

```bash
cmake -B build && cmake --build build -j
ctest --test-dir build --output-on-failure
node --test tests/plugin/test_couch_model.mjs
```

Two checks use the live session. `tests/live/smoke.sh` plays a pretend
controller and remote into a daemon of its own (a running Steam will react to
its Guide button). `tests/live/couch_mode.sh` enters and leaves Couch Mode and
compares the desktop before and after.

Design notes: [the plan](docs/omarchy-couch-os-plan.md) and
[ADR 0001](docs/adr/0001-build-couch-os-as-a-native-omarchy-plugin.md).
