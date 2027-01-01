#!/bin/bash
# Plays a pretend pad and remote into a dry-run daemon and checks what comes
# out. Uses a socket of its own, so the installed daemon can keep running.
#
#   tests/live/smoke.sh [build-dir]

set -euo pipefail

build=$(realpath "${1:-build}")
work=$(mktemp -d)
daemon=""
cleanup() {
  [[ -z $daemon ]] || kill "$daemon" 2>/dev/null || true
  rm -rf "$work"
}
trap cleanup EXIT
export XDG_RUNTIME_DIR="$work" XDG_CONFIG_HOME="$work"

failures=0
expect() { # <what> <pattern> <file>
  if grep -qE "$2" "$3"; then echo "ok    $1"; else echo "FAIL  $1"; failures=$((failures + 1)); fi
}

"$build/omarchy-couchd" --dry-run >"$work/events" 2>"$work/log" &
daemon=$!
sleep 0.5

"$build/virtual_input" pad >/dev/null \
  <<<"tap guide; wait 300; down guide; wait 800; up guide; wait 50; tap guide; wait 400; down guide; tap rb; up guide; wait 300"
grep -o '"action":"[a-z_]*"\|"mode":"[a-z_]*"\|"type":"device_[a-z]*"' "$work/events" | sed 's/.*:"//; s/"//' | tr '\n' ' ' >"$work/words"
expect "pad: tap goes home, hold points, tap returns, chord switches workspace" \
  "^device_added home pointer desktop workspace_next device_removed $" "$work/words"
expect "pad: recognised as xbox" '"family":"xbox"' "$work/events"

: >"$work/events"
"$build/virtual_input" remote >/dev/null <<<"tap home; wait 200; down home; wait 800; up home; tap up; wait 100"
if grep -q evdev_permission_denied "$work/events"; then
  echo "skip  remote: not readable without the udev rule (reported as it should be)"
else
  expect "remote: recognised" '"kind":"remote"' "$work/events"
  expect "remote: home key" '"action":"home"' "$work/events"
  expect "remote: hold points" '"mode":"pointer"' "$work/events"
fi

kill -TERM "$daemon"
status=0
wait "$daemon" || status=$?
daemon=""
[[ $status == 0 ]] && echo "ok    stops cleanly" || { echo "FAIL  exit $status"; failures=$((failures + 1)); }
[[ ! -e $work/omarchy-couchd.sock ]] && echo "ok    socket removed" || { echo "FAIL  socket left"; failures=$((failures + 1)); }
if (( failures )); then cat "$work/words" "$work/events" "$work/log"; exit 1; fi
