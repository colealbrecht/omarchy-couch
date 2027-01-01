#!/bin/bash
# Enters and leaves Couch Mode on the live desktop, and checks that everything
# it touches comes back exactly. Changes your desktop for a few seconds.

set -euo pipefail

survey() {
  omarchy display text size
  echo "idle $(omarchy toggle idle status)"
  echo "bar-off $(omarchy toggle enabled bar-off && echo yes || echo no)"
  echo "dock $(omarchy dock visibility)"
  echo "sink $(pactl get-default-sink)"
  hyprctl monitors -j | jq -c '.[] | [.name, .width, .height, .refreshRate, .x, .y, .scale, .transform]'
}
state() { omarchy-shell couch status | jq -r "$1"; }
settle() { # <couchActive>
  local try
  for try in {1..60}; do
    [[ $(state '"\(.couchActive) \(.busy)"') == "$1 false" ]] && return
    sleep 0.25
  done
  echo "FAIL  did not settle"; omarchy-shell couch status; exit 1
}

[[ $(state .couchActive) == false ]] || { echo "Leave Couch Mode first"; exit 2; }
before=$(survey)
omarchy-shell couch enterCouchMode >/dev/null
settle true
during=$(survey)
[[ $during != "$before" ]] && echo "ok    something changed" || { echo "FAIL  nothing changed"; exit 1; }
if [[ ${1:-} == --restart-shell ]]; then
  omarchy restart shell >/dev/null
  sleep 3
  settle true
  echo "ok    still in Couch Mode after the shell restarted"
fi
omarchy-shell couch exitCouchMode >/dev/null
settle false
after=$(survey)
if [[ $after == "$before" ]]; then
  echo "ok    everything restored"
else
  echo "FAIL  not restored:"
  diff <(echo "$before") <(echo "$after") || true
  exit 1
fi
