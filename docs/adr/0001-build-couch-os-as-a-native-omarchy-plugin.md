# 0001: Build Couch OS as a native Omarchy plugin with a C++ daemon

Status: Accepted
Date: 2027-01-01
Decision Owner: Repository owner
Consulted: None
Related Work: [Implementation plan](../omarchy-couch-os-plan.md)

## Context

The organization's `AGENTS.md` calls for C#, PowerShell, Blazor and MudBlazor,
xUnit and Pester, and deployment to Windows Server. Couch OS is a fullscreen
interface inside the Omarchy desktop on Linux. Omarchy's shell only loads
plugins written in QML, and controllers and remotes are read through Linux's
evdev and uinput.

## Decision

Follow the implementation plan where it conflicts with `AGENTS.md`:

- The interface is a QML plugin for the Omarchy shell.
- Input is handled by a small C++20 daemon run as a systemd user service.
- The installer is Bash. Tests use GoogleTest, `node --test` and Bash.
- The layout is the plan's: `daemon/`, `plugin/`, `packaging/`, `tests/`, `docs/`.

The rules in `AGENTS.md` that aren't tied to a language still apply: tests for
behavior, structured logs without sensitive data, no secrets, comments that say
why, and documentation kept current.

## Options Considered

1. QML plugin and C++ daemon.
2. A .NET daemon with the QML plugin.
3. A Blazor application in a fullscreen browser.

## Rationale

The shell requires QML whatever the daemon is written in. SDL2, libevdev and
libudev are C libraries, so C++ uses them without bindings, starts quickly and
adds no runtime. A Blazor application could not stand over other windows, type
into them, or follow the desktop's theme, and would still need a daemon.

## Consequences

- No approved .NET or PowerShell tooling applies. Maintainers need C++ and QML.
- The plugin runs unsandboxed in the shell, so all outside text is treated as
  untrusted and shown as plain text.
- An Omarchy update can change the shell's plugin interface.
- There is no `.azuredevops` pipeline. Tests are run by hand.

## Implementation Notes

Where the implementation departs from the plan, and why:

- **No `--stdio` bridge.** Quickshell has a socket type the plugin can use.
- **Controllers need no udev rule.** systemd already grants them to the person
  at the screen. The rule is for Bluetooth remotes, and it also stops a
  PlayStation touchpad from acting as a second mouse.
- **Displays change through `hyprctl eval`.** `omarchy hyprland monitor` saves
  what it sets, and a restart must come back to the desk layout.
- **The bar widget reaches the service through a shared singleton.** The shell
  does not hand a third-party widget its plugin's service.
- **Actions check `hyprctl locked`.** The shell does not tell such plugins
  whether the screen is locked.
- **The hotkey is SUPER+ALT+C.** SUPER+SHIFT+C opens the calendar.
- **json-c is a dependency**, for the daemon's protocol and settings.
- **Controllers are not grabbed**, so games can use them, and so can any other
  program that reads controllers.

## Review Plan

The repository owner reviews this when Omarchy changes its plugin interface, or
if Couch OS is to be supported on something other than Omarchy.
