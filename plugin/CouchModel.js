// Everything in the plugin that is a plain function of its input: settings,
// sanitizing, focus movement, and the commands Couch Mode runs. Kept free of
// QML so node can test it (tests/plugin/test_couch_model.mjs).

var ROLES = ["auto", "remote", "gamepad", "ignore"]
var TEXT_MIN = 9
var TEXT_MAX = 20

// ------------------------------------------------------------- untrusted text

// For text this plugin draws itself, always as plain text. Markup stays as it
// is, to be shown literally; what goes is anything that could break the line
// or reorder it: control characters and bidirectional overrides.
function sanitizeText(value, limit) {
  var text = String(value === undefined || value === null ? "" : value)
    .replace(/[\u0000-\u001f\u007f-\u009f\u200b-\u200f\u202a-\u202e\u2066-\u2069\ufeff]/g, " ")
    .replace(/\s+/g, " ").trim()
  var max = limit || 120
  var characters = Array.from(text)
  return characters.length > max ? characters.slice(0, max - 1).join("") + "…" : text
}

// For text handed to a notification or OSD, whose own format we can't set.
// Repeats until nothing changes, so "<<b>img>" can't reassemble into a tag,
// then drops any bracket left over.
function stripMarkup(value, limit) {
  var text = sanitizeText(value, 2000)
  var before
  do {
    before = text
    text = text.replace(/<[^<>]*>/g, "")
  } while (text !== before)
  return sanitizeText(text.replace(/[<>]/g, "").replace(/&/g, "+"), limit)
}

// Cover art comes from whatever is playing, so only schemes that show an image.
function safeArtUrl(value) {
  var url = String(value || "")
  return url.length < 4096 && /^(file:\/\/\/|https:\/\/|data:image\/)/.test(url) ? url : ""
}

// ------------------------------------------------------------------- settings

function isObject(value) {
  return value !== null && typeof value === "object" && !Array.isArray(value)
}

function clampNumber(value, low, high, fallback) {
  return typeof value === "number" && isFinite(value) ? Math.max(low, Math.min(high, value)) : fallback
}

function bool(value, fallback) {
  return typeof value === "boolean" ? value : fallback
}

function validUrl(value) {
  return typeof value === "string" && value.length <= 2048 && /^https?:\/\/[^\s"'<>\\]+$/.test(value)
}

function validDesktopId(value) {
  return typeof value === "string" && value.length <= 200 && /^[A-Za-z0-9_][A-Za-z0-9 ._+-]*$/.test(value)
}

function validArgv(value) {
  return Array.isArray(value) && value.length > 0 && value.length <= 32 && value[0] !== ""
    && value.every(function(word) { return typeof word === "string" && word.length <= 1024 })
}

// These two are written into the Lua that `hyprctl eval` runs, so nothing but
// a plain connector name or mode may pass.
function validOutput(value) {
  return typeof value === "string" && /^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$/.test(value)
}

function validMode(value) {
  return typeof value === "string" && /^[0-9]{3,5}x[0-9]{3,5}(@[0-9]{1,3}(\.[0-9]{1,3})?)?$/.test(value)
}

function validSinkName(value) {
  return typeof value === "string" && /^[A-Za-z0-9_][A-Za-z0-9_.:+-]{0,255}$/.test(value)
}

function defaultConfig() {
  return {
    version: 1,
    input: {
      deadzone: 0.18, pointerSpeed: 1400, scrollSpeed: 12, guideHoldMs: 600, passthroughHoldMs: 1500,
      navRepeatDelayMs: 400, navRepeatIntervalMs: 110, rumble: true
    },
    devices: {},
    autoPromptOnConnect: true,
    couch: {
      textSize: 16, keepAwake: true, hideBar: true, hideDock: true, audioSink: "", display: null,
      autoRestoreAfterCrash: false
    },
    osk: { compose: false },
    apps: {
      games: [],
      streaming: [
        { name: "YouTube", url: "https://www.youtube.com/" },
        { name: "YouTube Music", url: "https://music.youtube.com/" },
        { name: "Netflix", url: "https://www.netflix.com/browse" },
        { name: "Plex", url: "https://app.plex.tv/desktop" },
        { name: "Jellyfin", url: "" }
      ],
      pinned: ["omaview", "folio"]
    },
    gameWindows: ["^steam$", "^steam_app_\\d+$", "^gamescope$"]
  }
}

function normalizeApp(app) {
  if (!isObject(app)) return null
  var name = sanitizeText(app.name, 60)
  if (!name) return null
  if (validUrl(app.url)) return { name: name, url: app.url }
  if (validDesktopId(app.desktopId)) return { name: name, desktopId: app.desktopId }
  if (validArgv(app.command)) return { name: name, command: app.command.slice() }
  // Kept, as the Jellyfin placeholder is, but not shown until it is filled in.
  if (app.url === "") return { name: name, url: "" }
  return null
}

// What Omarchy's launcher looks for, in window classes and titles, to focus a
// web app that is already open. It takes a regular expression.
function windowPattern(app) {
  var literal = function(text) { return text.replace(/[^A-Za-z0-9 ]/g, ".") }
  // Chromium browsers put the address in the class: chrome-www.netflix.com__browse-Default.
  // A name alone would also match any tab or terminal with it in the title.
  var address = /^https?:\/\/([^\/:?#@]+)(\/[^?#]*)?(?:[?#]|$)/i.exec(app.url)
  if (address) return "[a-z]+-" + literal(address[1]) + "_" + literal(address[2] || "/") + "-"
  // The class leaves the port out, so it can't tell apart two apps on one host.
  return literal(app.name)
}

function normalizeDisplay(display) {
  if (!isObject(display) || !validOutput(display.output) || !validMode(display.mode)) return null
  return {
    output: display.output, mode: display.mode,
    scale: clampNumber(display.scale, 0.5, 4, 1), focus: bool(display.focus, true)
  }
}

// Fills in and checks a settings file. Settings this version doesn't know are
// kept, so that saving from the couch never drops something added by hand.
function normalizeConfig(raw) {
  var base = defaultConfig()
  var from = isObject(raw) ? raw : {}
  var out = Object.assign({}, from, { version: 1 })

  var input = isObject(from.input) ? from.input : {}
  out.input = Object.assign({}, input, {
    deadzone: clampNumber(input.deadzone, 0.02, 0.6, base.input.deadzone),
    pointerSpeed: clampNumber(input.pointerSpeed, 100, 6000, base.input.pointerSpeed),
    scrollSpeed: clampNumber(input.scrollSpeed, 1, 60, base.input.scrollSpeed),
    guideHoldMs: clampNumber(input.guideHoldMs, 200, 3000, base.input.guideHoldMs),
    passthroughHoldMs: clampNumber(input.passthroughHoldMs, 500, 5000, base.input.passthroughHoldMs),
    navRepeatDelayMs: clampNumber(input.navRepeatDelayMs, 150, 2000, base.input.navRepeatDelayMs),
    navRepeatIntervalMs: clampNumber(input.navRepeatIntervalMs, 30, 1000, base.input.navRepeatIntervalMs),
    rumble: bool(input.rumble, base.input.rumble)
  })

  out.devices = {}
  var devices = isObject(from.devices) ? from.devices : {}
  Object.keys(devices).slice(0, 100).forEach(function(id) {
    if (isObject(devices[id]) && ROLES.indexOf(devices[id].role) > 0 && /^[\x21-\x7e]{1,64}$/.test(id))
      out.devices[id] = { role: devices[id].role, name: sanitizeText(devices[id].name, 60) }
  })

  out.autoPromptOnConnect = bool(from.autoPromptOnConnect, base.autoPromptOnConnect)

  var couch = isObject(from.couch) ? from.couch : {}
  out.couch = Object.assign({}, couch, {
    // null leaves text alone in Couch Mode.
    textSize: couch.textSize === null ? null
      : Math.round(clampNumber(couch.textSize, TEXT_MIN, TEXT_MAX, base.couch.textSize)),
    keepAwake: bool(couch.keepAwake, base.couch.keepAwake),
    hideBar: bool(couch.hideBar, base.couch.hideBar),
    hideDock: bool(couch.hideDock, base.couch.hideDock),
    audioSink: validSinkName(couch.audioSink) ? couch.audioSink : "",
    display: normalizeDisplay(couch.display),
    autoRestoreAfterCrash: bool(couch.autoRestoreAfterCrash, base.couch.autoRestoreAfterCrash)
  })

  out.osk = Object.assign({}, isObject(from.osk) ? from.osk : {},
    { compose: bool(isObject(from.osk) ? from.osk.compose : undefined, base.osk.compose) })

  var apps = isObject(from.apps) ? from.apps : {}
  function list(key) {
    return (Array.isArray(apps[key]) ? apps[key] : base.apps[key]).slice(0, 60).map(normalizeApp).filter(Boolean)
  }
  out.apps = Object.assign({}, apps, {
    games: list("games"),
    streaming: list("streaming"),
    pinned: (Array.isArray(apps.pinned) ? apps.pinned : base.apps.pinned).filter(validDesktopId).slice(0, 60)
  })

  out.gameWindows = (Array.isArray(from.gameWindows) ? from.gameWindows : base.gameWindows).filter(function(pattern) {
    if (typeof pattern !== "string" || pattern.length > 200) return false
    try { new RegExp(pattern); return true } catch (e) { return false }
  })
  return out
}

function parseConfig(text) {
  try { return normalizeConfig(JSON.parse(text)) } catch (e) { return normalizeConfig(null) }
}

function togglePinned(pinned, desktopId) {
  if (!validDesktopId(desktopId)) return pinned.slice()
  return pinned.indexOf(desktopId) >= 0
    ? pinned.filter(function(id) { return id !== desktopId })
    : pinned.concat([desktopId])
}

function isGameWindow(appId, isFullscreen, patterns) {
  if (!isFullscreen || !appId) return false
  return patterns.some(function(pattern) { return new RegExp(pattern, "i").test(appId) })
}

// ----------------------------------------------------------------- navigation

// Moves over rows of differing lengths. Up and down keep the column where the
// next row reaches that far; empty rows are stepped over; edges hold still.
function moveFocus(rowLengths, row, column, direction) {
  var at = clampFocus(rowLengths, row, column)
  if (direction === "left") return { row: at.row, column: Math.max(0, at.column - 1) }
  if (direction === "right")
    return { row: at.row, column: Math.min(Math.max(0, (rowLengths[at.row] || 0) - 1), at.column + 1) }
  var step = direction === "up" ? -1 : 1
  for (var next = at.row + step; next >= 0 && next < rowLengths.length; next += step)
    if (rowLengths[next] > 0) return { row: next, column: Math.min(at.column, rowLengths[next] - 1) }
  return at
}

// The nearest place that exists, for when the rows changed under the focus.
function clampFocus(rowLengths, row, column) {
  var target = Math.max(0, Math.min(rowLengths.length - 1, row))
  for (var distance = 0; distance < rowLengths.length; distance++) {
    var candidates = [target - distance, target + distance]
    for (var i = 0; i < 2; i++)
      if (rowLengths[candidates[i]] > 0)
        return { row: candidates[i], column: Math.max(0, Math.min(rowLengths[candidates[i]] - 1, column)) }
  }
  return { row: 0, column: 0 }
}

// The next of a list of choices, stopping at the ends.
function stepChoice(choices, current, delta) {
  var index = choices.indexOf(current)
  return choices.length ? choices[Math.max(0, Math.min(choices.length - 1, (index < 0 ? 0 : index) + delta))] : current
}

// ------------------------------------------------------------------- keyboard

function keyRow(characters) {
  return characters.split("").map(function(c) { return { text: c } })
}

// Each key has text to type, or an action, and a width in key units.
function keyboardRows(layer) {
  var letters = layer === "upper" ? ["QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"] : ["qwertyuiop", "asdfghjkl", "zxcvbnm"]
  var rows = layer === "symbols"
    ? [keyRow("1234567890"), keyRow("!@#$%^&*()"), keyRow("-_=+[]{}\\|"), keyRow(";:'\",.<>/?").concat([{ text: "`" }, { text: "~" }])]
    : [keyRow("1234567890"), keyRow(letters[0]), keyRow(letters[1]).concat([{ text: "'" }]), keyRow(letters[2]).concat(keyRow(",.-"))]
  rows.push(["https://", "www.", ".com", ".tv", "@", "/"].map(function(token) {
    return { text: token, width: token.length > 1 ? 1.8 : 1 }
  }))
  rows.push([
    { action: "shift", width: 1.5 }, { action: "symbols", width: 1.5 }, { action: "space", width: 3 },
    { action: "backspace", width: 1.5 }, { action: "submit", width: 1.5 }, { action: "compose", width: 1.5 },
    { action: "close", width: 1.5 }
  ])
  return rows
}

// Keys vary in width, so going up or down lands on the key drawn there
// rather than on the one with the same number.
function moveKey(rows, row, column, direction) {
  if (direction === "left" || direction === "right") {
    var length = rows[row].length
    return { row: row, column: (column + (direction === "left" ? length - 1 : 1)) % length }
  }
  var next = row + (direction === "up" ? -1 : 1)
  if (next < 0 || next >= rows.length) return { row: row, column: column }
  function centers(keys) {
    var total = keys.reduce(function(sum, key) { return sum + (key.width || 1) }, 0)
    var at = 0
    return keys.map(function(key) {
      var center = (at + (key.width || 1) / 2) / total
      at += key.width || 1
      return center
    })
  }
  var from = centers(rows[row])[column]
  var best = 0
  centers(rows[next]).forEach(function(center, index, all) {
    if (Math.abs(center - from) < Math.abs(all[best] - from) - 1e-9) best = index
  })
  return { row: next, column: best }
}

function isAscii(text) {
  return /^[\x20-\x7e]*$/.test(text)
}

// ----------------------------------------------------------------- Couch Mode

// The three lines of `omarchy display text size`.
function parseTextSize(output) {
  var size = /^text size:\s*(\d+)( \(default\))?/m.exec(output || "")
  if (!size) return null
  var factor = /^gtk text-scaling-factor:\s*([0-9.]+)/m.exec(output)
  var terminal = /^terminal font:\s*([0-9.]+)/m.exec(output)
  return {
    size: Number(size[1]), isDefault: !!size[2],
    factor: factor ? Number(factor[1]) : null, terminal: terminal ? Number(terminal[1]) : null
  }
}

// Omarchy sets the terminal font from the text size. One changed on its own
// couldn't be put back with that command, so then Couch Mode leaves text be.
function isTextSizeRestorable(text) {
  return !!text && (text.terminal === null || text.terminal === Math.floor(text.size * 9 / 12 + 0.5))
}

function parseMonitors(output) {
  var list
  try { list = JSON.parse(output) } catch (e) { return [] }
  if (!Array.isArray(list)) return []
  return list.filter(function(monitor) {
    return isObject(monitor) && validOutput(monitor.name) && !monitor.disabled && monitor.width > 0 && monitor.height > 0
  }).map(function(monitor) {
    return {
      name: monitor.name,
      description: sanitizeText(monitor.description, 60),
      mode: Math.round(monitor.width) + "x" + Math.round(monitor.height) + "@" + Number(monitor.refreshRate || 60).toFixed(2),
      x: Math.round(monitor.x || 0), y: Math.round(monitor.y || 0),
      scale: clampNumber(monitor.scale, 0.1, 10, 1),
      transform: clampNumber(monitor.transform, 0, 7, 0),
      modes: (Array.isArray(monitor.availableModes) ? monitor.availableModes : [])
        .map(function(mode) { return String(mode).replace(/Hz$/, "") }).filter(validMode)
    }
  })
}

// One choice per resolution, at its fastest rate, biggest first.
function displayChoices(monitor) {
  var best = {}
  monitor.modes.forEach(function(mode) {
    var size = mode.split("@")[0]
    if (!best[size] || Number(mode.split("@")[1] || 0) > Number(best[size].split("@")[1] || 0)) best[size] = mode
  })
  return Object.keys(best).sort(function(a, b) {
    return b.split("x")[0] * b.split("x")[1] - a.split("x")[0] * a.split("x")[1]
  }).slice(0, 8).map(function(size) {
    return { output: monitor.name, mode: best[size], scale: Number(size.split("x")[0]) >= 3840 ? 2 : 1, focus: true }
  })
}

// Every display profile on offer, "none" first. The saved one stays in the
// list while its TV is unplugged, or looking at the setting would lose it.
function displayProfiles(monitors, saved) {
  var list = [null]
  monitors.forEach(function(monitor) { list = list.concat(displayChoices(monitor)) })
  var key = displayKey(saved)
  if (saved && !list.some(function(choice) { return displayKey(choice) === key })) list.push(saved)
  return list
}

function displayKey(display) {
  return display ? display.output + " " + display.mode : ""
}

function monitorRule(output, mode, position, scale, transform) {
  if (!validOutput(output) || !validMode(mode) || !/^(auto|-?\d+x-?\d+)$/.test(position)) return ""
  return "hl.monitor({ output = \"" + output + "\", mode = \"" + mode + "\", position = \"" + position
    + "\", scale = " + Number(scale) + ", transform = " + Math.round(Number(transform) || 0) + " })"
}

// What to remember before Couch Mode changes anything, and only what it will
// change. `now` holds the desktop as found: { text, stayAwake, barHidden,
// dock, sink, sinks, monitors }. A field that couldn't be read is left out,
// since it couldn't be restored either.
function buildSnapshot(config, now, session, enteredAt) {
  var couch = config.couch
  var previous = {}
  var skipped = []
  if (couch.textSize !== null) {
    if (isTextSizeRestorable(now.text)) previous.text = now.text
    else skipped.push("text")
  }
  if (couch.keepAwake && typeof now.stayAwake === "boolean") previous.stayAwake = now.stayAwake
  if (couch.hideBar && typeof now.barHidden === "boolean") previous.barHidden = now.barHidden
  if (couch.hideDock && ["always", "first-app", "hidden", "off"].indexOf(now.dock) >= 0) previous.dock = now.dock
  if (couch.audioSink) {
    var isPresent = now.sinks.some(function(sink) { return sink.name === couch.audioSink })
    if (isPresent && validSinkName(now.sink)) previous.sink = now.sink
    else skipped.push("audio")
  }
  if (couch.display) {
    var isConnected = now.monitors.some(function(monitor) { return monitor.name === couch.display.output })
    if (isConnected) previous.monitors = now.monitors.map(function(monitor) {
      return {
        name: monitor.name, mode: monitor.mode, x: monitor.x, y: monitor.y,
        scale: monitor.scale, transform: monitor.transform
      }
    })
    else skipped.push("display")
  }
  return { snapshot: { version: 1, active: true, session: session, enteredAt: enteredAt, previous: previous }, skipped: skipped }
}

function sinkStep(name, sinks) {
  var found = sinks.filter(function(sink) { return sink.name === name })[0]
  return found ? { field: "sink", argv: ["omarchy-audio-output-set-default", String(found.id), name] } : null
}

function applySteps(config, previous, sinks) {
  var couch = config.couch
  var steps = []
  if (previous.text) steps.push({ field: "text", argv: ["omarchy-display-text-size", String(couch.textSize)] })
  if (previous.stayAwake === false) steps.push({ field: "stayAwake", argv: ["omarchy-toggle-idle", "stay-awake"] })
  if (previous.barHidden === false) steps.push({ field: "barHidden", argv: ["omarchy-toggle-bar", "on"] })
  if (previous.dock !== undefined && previous.dock !== "hidden" && previous.dock !== "off")
    steps.push({ field: "dock", argv: ["omarchy-dock", "visibility", "hidden"] })
  if (previous.sink) steps.push(sinkStep(couch.audioSink, sinks))
  if (previous.monitors) {
    var display = couch.display
    // "auto" because the new size may not fit where the monitor stands now.
    var before = previous.monitors.filter(function(monitor) { return monitor.name === display.output })[0]
    var lua = monitorRule(display.output, display.mode, previous.monitors.length > 1 ? "auto" : "0x0", display.scale,
      before ? before.transform : 0)
    if (display.focus) lua += " hl.dispatch(hl.dsp.focus({ monitor = \"" + display.output + "\" }))"
    // `hyprctl eval` changes the running session only. `omarchy hyprland
    // monitor` would save it, and a restart must come back to the desk layout.
    steps.push({ field: "monitors", argv: ["hyprctl", "eval", lua] })
  }
  return steps.filter(Boolean)
}

// Undoes applySteps in reverse. The snapshot is read back from disk, so its
// values are checked again. Hardware that has since gone is skipped: there is
// nothing to restore on it, and it must not hold the rest up.
function restoreSteps(snapshot, sinks, monitors) {
  var previous = isObject(snapshot) && isObject(snapshot.previous) ? snapshot.previous : {}
  var steps = []
  if (Array.isArray(previous.monitors)) {
    var rules = previous.monitors.filter(function(monitor) {
      return isObject(monitor) && monitors.some(function(live) { return live.name === monitor.name })
    }).map(function(monitor) {
      return monitorRule(monitor.name, monitor.mode, Math.round(monitor.x) + "x" + Math.round(monitor.y),
        clampNumber(monitor.scale, 0.1, 10, 1), clampNumber(monitor.transform, 0, 7, 0))
    }).filter(Boolean)
    // In one eval, so the monitors never overlap on the way.
    if (rules.length) steps.push({ field: "monitors", argv: ["hyprctl", "eval", rules.join(" ")] })
  }
  if (validSinkName(previous.sink)) steps.push(sinkStep(previous.sink, sinks))
  if (["always", "first-app", "hidden", "off"].indexOf(previous.dock) >= 0)
    steps.push({ field: "dock", argv: ["omarchy-dock", "visibility", previous.dock] })
  if (typeof previous.barHidden === "boolean")
    steps.push({ field: "barHidden", argv: ["omarchy-toggle-bar", previous.barHidden ? "on" : "off"] })
  if (typeof previous.stayAwake === "boolean")
    steps.push({ field: "stayAwake", argv: ["omarchy-toggle-idle", previous.stayAwake ? "stay-awake" : "allow-idle"] })
  var text = previous.text
  if (isObject(text) && text.size >= TEXT_MIN && text.size <= TEXT_MAX) {
    steps.push({ field: "text", argv: ["omarchy-display-text-size", text.isDefault ? "reset" : String(Math.round(text.size))] })
    // Set by hand, perhaps, and not what the text size works out to.
    if (typeof text.factor === "number" && text.factor >= 0.5 && text.factor <= 3 && !(text.isDefault && text.factor === 1))
      steps.push({ field: "text", argv: ["gsettings", "set", "org.gnome.desktop.interface", "text-scaling-factor", String(text.factor)] })
  }
  return steps.filter(Boolean)
}

// "none", "resume" when only the shell restarted and Couch Mode still holds,
// or "recover" when the session it belonged to is gone.
function snapshotState(text, session) {
  var snapshot
  try { snapshot = JSON.parse(text) } catch (e) { return { state: "none", snapshot: null } }
  if (!isObject(snapshot) || snapshot.active !== true) return { state: "none", snapshot: null }
  return { state: session && snapshot.session === session ? "resume" : "recover", snapshot: snapshot }
}

// -------------------------------------------------------------- Bluetooth

function parseBluetoothDevices(output) {
  var list
  try { list = JSON.parse(output) } catch (e) { return [] }
  if (!Array.isArray(list)) return []
  return list.slice(0, 50).filter(function(device) {
    return isObject(device) && /^([0-9A-F]{2}:){5}[0-9A-F]{2}$/.test(device.address)
  }).map(function(device) {
    return {
      address: device.address,
      id: "bt:" + device.address.toLowerCase(),
      name: sanitizeText(device.label || device.name || device.address, 60),
      isPaired: device.paired === true, isConnected: device.connected === true,
      battery: typeof device.battery === "number" && device.battery >= 0 && device.battery <= 100 ? device.battery : -1,
      icon: /^input-/.test(device.icon) ? device.icon : ""
    }
  })
}

if (typeof module !== "undefined") {
  module.exports = {
    ROLES, sanitizeText, stripMarkup, safeArtUrl, validUrl, validDesktopId, validArgv, validOutput, validMode,
    validSinkName, defaultConfig, normalizeConfig, windowPattern, parseConfig, togglePinned, isGameWindow, moveFocus,
    clampFocus, stepChoice, keyboardRows, moveKey, isAscii, parseTextSize, isTextSizeRestorable, parseMonitors, displayChoices,
    displayProfiles, displayKey, monitorRule, buildSnapshot, applySteps, restoreSteps, snapshotState,
    parseBluetoothDevices
  }
}
