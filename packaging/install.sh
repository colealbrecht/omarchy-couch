#!/bin/bash
# Builds Couch OS and installs it for the current user. Safe to run again.
#
#   packaging/install.sh              Daemon, user service and shell plugin
#   packaging/install.sh --bar        ...and put the widget on the bar
#   packaging/install.sh --hotkey     ...and bind SUPER+ALT+C to Couch Home
#   packaging/install.sh --udev       Only the udev rule for remotes (sudo)
#   packaging/install.sh --uninstall  Take it all out again, except settings

set -euo pipefail

repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
plugin_id="calbrecht.couch"
config_home="${XDG_CONFIG_HOME:-$HOME/.config}"
plugin_dir="$HOME/.config/omarchy/plugins/$plugin_id"
unit_dir="$config_home/systemd/user"
binary="$HOME/.local/bin/omarchy-couchd"
bindings="$HOME/.config/hypr/bindings.lua"
rules="/etc/udev/rules.d/70-omarchy-couch-input.rules"
binding='o.bind("SUPER + ALT + C", "Couch Home", "omarchy-shell shell toggle calbrecht.couch")'

say() { printf '%s\n' "$*"; }
fail() { printf 'install.sh: %s\n' "$*" >&2; exit 1; }

usage() { sed -n '2,/^$/s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; }

install_udev() {
  [[ -t 0 ]] || fail "--udev asks for your password, so run it in a terminal"
  say "This installs $rules,"
  say "which lets you read Bluetooth remotes (not keyboards). It needs sudo."
  sudo install -m 644 "$repo/packaging/70-omarchy-couch-input.rules" "$rules"
  sudo udevadm control --reload
  sudo udevadm trigger --subsystem-match=input --action=change
  say "Installed. Reconnect the remote if it isn't picked up within a few seconds."
}

build() {
  local tool
  for tool in cmake g++ pkg-config; do
    command -v "$tool" >/dev/null || fail "$tool is missing (omarchy pkg add cmake gcc pkgconf)"
  done
  pkg-config --exists sdl2 libevdev libudev json-c || fail "missing one of: sdl2-compat libevdev systemd-libs json-c"
  cmake -S "$repo" -B "$repo/build" -DBUILD_TESTING=OFF >/dev/null
  cmake --build "$repo/build" --parallel --target omarchy-couchd >/dev/null
}

install_daemon() {
  install -Dm755 "$repo/build/omarchy-couchd" "$binary"
  install -Dm644 "$repo/packaging/omarchy-couchd.service" "$unit_dir/omarchy-couchd.service"
  systemctl --user daemon-reload
  systemctl --user enable --quiet omarchy-couchd
  systemctl --user restart omarchy-couchd
  say "Daemon running: $binary"
}

install_plugin() {
  omarchy plugin validate "$repo/plugin" >/dev/null || fail "the plugin does not validate"
  local had_plugin=0
  [[ -d $plugin_dir ]] && had_plugin=1
  # Plain copies: the shell refuses a plugin with symlinks in it.
  mkdir -p "$(dirname "$plugin_dir")"
  rm -rf -- "${plugin_dir:?}"
  cp -r --no-preserve=mode "$repo/plugin" "$plugin_dir"
  omarchy plugin validate "$plugin_dir" >/dev/null || fail "the installed plugin does not validate"
  omarchy-shell shell rescanPlugins >/dev/null
  # The registry scans in the background; enabling waits for it to know us.
  local try
  for try in {1..20}; do
    omarchy plugin enable "$plugin_id" >/dev/null 2>&1 && break
    (( try < 20 )) || fail "the shell did not pick the plugin up"
    sleep 0.25
  done
  if (( had_plugin )); then
    # The shell keeps the service of a keepLoaded plugin across reloads, so an
    # update only takes hold with a fresh shell.
    say "Restarting the shell to load the update..."
    omarchy restart shell >/dev/null
  fi
  say "Plugin enabled: $plugin_dir"
}

install_hotkey() {
  [[ -f $bindings ]] || fail "$bindings does not exist"
  if grep -qF "$plugin_id" "$bindings"; then
    say "Hotkey already in $bindings"
    return
  fi
  if omarchy menu keybindings --print 2>/dev/null | grep -qE '^SUPER ALT \+ C +→'; then
    fail "SUPER+ALT+C is already bound to something else"
  fi
  local backup
  backup="$bindings.bak.$(date +%s)"
  cp -- "$bindings" "$backup"
  printf '\n-- Couch OS: open or close Couch Home\n%s\n' "$binding" >>"$bindings"
  hyprctl reload >/dev/null
  local errors
  errors=$(hyprctl configerrors | sed '/^[[:space:]]*$/d;/^no errors$/Id')
  if [[ -n $errors ]]; then
    cp -- "$backup" "$bindings"
    hyprctl reload >/dev/null
    fail "Hyprland rejected the binding, so it was taken out again: $errors"
  fi
  say "SUPER+ALT+C opens Couch Home (backup: $backup)"
}

uninstall() {
  # Leave Couch Mode first, while there is still something to restore with.
  if omarchy-shell couch status 2>/dev/null | grep -q '"couchActive":true'; then
    omarchy-shell couch exitCouchMode >/dev/null
    local try
    for try in {1..40}; do
      omarchy-shell couch status | grep -q '"couchActive":true' || break
      (( try < 40 )) || fail "could not leave Couch Mode; nothing was removed"
      sleep 0.25
    done
  fi
  omarchy plugin disable "$plugin_id" >/dev/null 2>&1 || true
  systemctl --user disable --now --quiet omarchy-couchd 2>/dev/null || true
  rm -f -- "$binary" "$unit_dir/omarchy-couchd.service"
  rm -rf -- "${plugin_dir:?}"
  systemctl --user daemon-reload
  omarchy-shell shell rescanPlugins >/dev/null 2>&1 || true
  say "Removed. Left in place:"
  say "  $config_home/omarchy-couch (your settings)"
  if grep -qsF "$plugin_id" "$bindings"; then say "  the Couch OS lines in $bindings"; fi
  if [[ -e $rules ]]; then say "  $rules (sudo rm it)"; fi
}

want_bar=0
want_hotkey=0
for argument in "$@"; do
  case $argument in
    --bar) want_bar=1 ;;
    --hotkey) want_hotkey=1 ;;
    --udev) install_udev; exit 0 ;;
    --uninstall) uninstall; exit 0 ;;
    -h | --help) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
  esac
done

(( EUID != 0 )) || fail "run this as yourself, not as root"
build
install_daemon
install_plugin
if (( want_bar )); then omarchy bar put "$plugin_id" --section right >/dev/null && say "Widget added to the bar"; fi
if (( want_hotkey )); then install_hotkey; fi
[[ -e $rules ]] || say "For Bluetooth remotes, also run: $repo/packaging/install.sh --udev"
