import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Services.Mpris
import Quickshell.Services.Pipewire
import Quickshell.Wayland
import qs.Commons
import qs.Commons as Commons
import "CouchModel.js" as CouchModel

// The plugin's state and everything it does to the system: the daemon's
// socket, settings, Couch Mode, and launching. The views only show it.
Item {
  id: root

  property var shell: null
  property var manifest: null
  readonly property string pluginId: "calbrecht.couch"
  readonly property string home: Quickshell.env("HOME")
  readonly property string configDir: (Quickshell.env("XDG_CONFIG_HOME") || home + "/.config") + "/omarchy-couch"
  readonly property string stateDir: (Quickshell.env("XDG_STATE_HOME") || home + "/.local/state") + "/omarchy-couch"
  // Tells this Hyprland session from any other, before or after it.
  readonly property string session: Quickshell.env("HYPRLAND_INSTANCE_SIGNATURE") || ""

  property var config: CouchModel.normalizeConfig(null)
  property var devices: []
  property var daemonErrors: []
  property string daemonMode: ""
  readonly property bool isConnected: socket.connected && daemonMode !== ""
  readonly property int deviceCount: devices.length
  // The glyphs to hint with: those of whatever was pressed last.
  property string activeFamily: ""

  property bool isHomeOpen: false
  property bool isTyping: false
  property bool isOskOpen: false
  property bool isPointerOn: false

  property bool isCouchActive: false
  property bool isCouchBusy: false
  property var snapshot: null
  // A snapshot left by a session that ended in Couch Mode.
  property bool needsRecovery: false
  property string promptKind: ""
  property string promptDevice: ""

  // An input for whichever view is up.
  signal inputAction(string action, bool isRepeat)

  Commons.Translations { id: strings; directory: Qt.resolvedUrl("i18n") }
  function t(key) { return strings.t(key) }
  function tn(key, count) { return strings.tn(key, count) }

  // ------------------------------------------------------------- processes

  // Runs argv, never a shell line, and calls back with (exitCode, stdout).
  Component {
    id: runnerComponent
    Process {
      id: runner
      property var callback: null
      property int limitMs: 15000
      property int code: -1
      property bool hasExited: false
      property bool hasOutput: false
      function finish() {
        if (!hasExited || !hasOutput) return
        var done = callback
        callback = null
        if (done) done(code, collector.text)
        runner.destroy()
      }
      stdout: StdioCollector {
        id: collector
        waitForEnd: true
        onStreamFinished: { runner.hasOutput = true; runner.finish() }
      }
      onExited: function(exitCode) { code = exitCode; hasExited = true; finish() }
      property Timer guard: Timer {
        interval: runner.limitMs
        running: runner.running
        onTriggered: runner.signal(15)
      }
    }
  }

  function run(argv, callback, limitMs) {
    var process = runnerComponent.createObject(root, { command: argv, callback: callback || null, limitMs: limitMs || 15000 })
    process.running = true
  }

  // Runs steps one after another and reports the fields that failed.
  function runSteps(steps, done) {
    var failed = []
    function next(index) {
      if (index >= steps.length) { done(failed); return }
      root.run(steps[index].argv, function(code) {
        if (code !== 0) {
          console.warn("couch: step failed:", steps[index].field, "exit", code)
          if (failed.indexOf(steps[index].field) < 0) failed.push(steps[index].field)
        }
        next(index + 1)
      })
    }
    next(0)
  }

  function notify(title, body) {
    root.run(["omarchy-notification-send", "-g", "󰮂", CouchModel.stripMarkup(title, 80), CouchModel.stripMarkup(body, 200)])
  }

  // Shown in Couch Home while it is open: it covers the notifications.
  property string homeMessage: ""
  function announce(title, body) {
    if (!root.isHomeOpen) { root.notify(title, body || ""); return }
    root.homeMessage = CouchModel.sanitizeText(body ? title + " " + body : title, 200)
    homeMessageTimer.restart()
  }
  Timer { id: homeMessageTimer; interval: 5000; onTriggered: root.homeMessage = "" }

  // A pad keeps working while the screen is locked, and the lock covers the
  // overlay without stopping it. Nothing may be launched or opened behind it.
  function ifUnlocked(action) {
    root.run(["hyprctl", "locked", "-j"], function(code, output) {
      var isLocked = true
      try { isLocked = JSON.parse(output).locked !== false } catch (e) {}
      if (!isLocked) action()
    }, 2000)
  }

  // --------------------------------------------------------------- settings

  FileView {
    id: configFile
    path: root.hasDirectories ? root.configDir + "/config.json" : ""
    watchChanges: true
    printErrors: false
    onFileChanged: reload()
    onLoaded: root.config = CouchModel.parseConfig(text())
    // The defaults, written out to be edited. Only when there is no file: one
    // that can't be read must not be replaced.
    onLoadFailed: function(error) { if (error === FileViewError.FileNotFound) root.updateConfig(function() {}) }
    onSaved: root.send({ cmd: "reload_config" })
    onSaveFailed: root.announce(root.t("error.configSave"))
  }

  function updateConfig(change) {
    var next = Util.cloneJson(root.config)
    change(next)
    root.config = CouchModel.normalizeConfig(next)
    configFile.setText(JSON.stringify(root.config, null, 2) + "\n")
  }

  function roleOf(deviceId) {
    return root.config.devices[deviceId] ? root.config.devices[deviceId].role : "auto"
  }

  function setRole(deviceId, name, role) {
    root.updateConfig(function(next) {
      if (role === "auto") delete next.devices[deviceId]
      else next.devices[deviceId] = { role: role, name: name }
    })
  }

  // ----------------------------------------------------------------- daemon

  Socket {
    id: socket
    path: Quickshell.env("XDG_RUNTIME_DIR") + "/omarchy-couchd.sock"
    parser: SplitParser { onRead: function(line) { root.receive(line) } }
    onConnectionStateChanged: {
      if (connected) {
        root.retryMs = 1000
        root.sendLine({ cmd: "get_state" })
      } else {
        root.daemonMode = ""
        root.devices = []
        root.isPointerOn = false
      }
    }
  }

  // Runs only while the daemon is away, and less and less often.
  property int retryMs: 1000
  Timer {
    interval: root.retryMs
    repeat: true
    running: !socket.connected
    onTriggered: {
      root.retryMs = Math.min(60000, root.retryMs * 2)
      socket.connected = true
    }
  }

  function sendLine(message) {
    socket.write(JSON.stringify(message) + "\n")
    socket.flush()
  }

  function send(message) {
    if (!root.isConnected) return false
    root.sendLine(message)
    return true
  }

  function receive(line) {
    if (line.length > 65536) return
    var message
    try { message = JSON.parse(line) } catch (e) { return }
    if (!message || typeof message !== "object") return
    switch (message.type) {
    case "state":
      root.devices = (Array.isArray(message.devices) ? message.devices : []).slice(0, 32).map(root.cleanDevice)
      root.daemonErrors = (Array.isArray(message.errors) ? message.errors : []).slice(0, 8)
        .map(function(error) { return CouchModel.sanitizeText(error && error.code, 60) })
      var isFirst = root.daemonMode === ""
      root.daemonMode = String(message.mode || "desktop")
      if (isFirst) {
        // A pointer the daemon was already driving stays on.
        root.isPointerOn = root.daemonMode === "pointer"
        root.syncMode()
      }
      break
    case "device_added":
      var device = root.cleanDevice(message)
      root.devices = root.devices.filter(function(other) { return other.id !== device.id }).concat([device])
      root.maybePrompt(device)
      break
    case "device_removed":
      root.devices = root.devices.filter(function(other) { return other.id !== message.id })
      break
    case "mode_changed":
      root.daemonMode = String(message.mode || "desktop")
      if (/^guide_/.test(String(message.reason || ""))) {
        root.isPointerOn = root.daemonMode === "pointer"
        root.rumble()
      }
      root.syncMode()
      break
    case "input":
      var source = root.devices.filter(function(other) { return other.id === message.deviceId })[0]
      if (source) root.activeFamily = source.family
      root.handleInput(String(message.action || ""), message.repeat === true)
      break
    }
  }

  function cleanDevice(device) {
    return {
      id: CouchModel.sanitizeText(device.id, 64),
      kind: device.kind === "remote" ? "remote" : "gamepad",
      name: CouchModel.sanitizeText(device.name, 60),
      family: ["xbox", "playstation", "nintendo", "remote"].indexOf(device.family) >= 0 ? device.family : "generic"
    }
  }

  function rumble() {
    if (root.config.input.rumble) root.send({ cmd: "rumble", deviceId: "*", weak: 0.25, strong: 0, durationMs: 40 })
  }

  // ------------------------------------------------------------- input mode

  readonly property var activeWindow: ToplevelManager.activeToplevel
  readonly property bool isGameFocused: !!activeWindow
    && CouchModel.isGameWindow(activeWindow.appId, activeWindow.fullscreen, config.gameWindows)

  // What the buttons should do follows from what is on screen.
  readonly property string wantedMode: isOskOpen || (isHomeOpen && isTyping) ? "osk"
    : isHomeOpen ? "couch_ui"
    : isPointerOn ? "pointer"
    : isGameFocused ? "passthrough" : "desktop"
  onWantedModeChanged: syncMode()

  function syncMode() {
    if (root.isConnected && root.daemonMode !== root.wantedMode) root.send({ cmd: "set_mode", mode: root.wantedMode })
  }

  function handleInput(action, isRepeat) {
    switch (action) {
    case "home":
      root.isOskOpen = false
      if (root.isHomeOpen) root.closeHome()
      else root.ifUnlocked(function() { root.openHome("home") })
      break
    case "summon": root.ifUnlocked(function() { root.openHome("home") }); break
    case "workspace_prev": root.switchWorkspace("r-1"); break
    case "workspace_next": root.switchWorkspace("r+1"); break
    case "osk": root.isOskOpen = true; break
    default: root.inputAction(action, isRepeat)
    }
  }

  function switchWorkspace(target) {
    root.run(["hyprctl", "dispatch", "hl.dsp.focus({ workspace = \"" + target + "\" })"])
  }

  function openHome(view) {
    root.promptKind = ""
    root.isOskOpen = false
    if (root.shell) root.shell.summon(root.pluginId, JSON.stringify({ view: view }))
    root.rumble()
  }

  function closeHome() {
    if (root.shell) root.shell.hide(root.pluginId)
  }

  function togglePointer() {
    root.isPointerOn = !root.isPointerOn
    return root.isPointerOn
  }

  // ------------------------------------------------------------------ typing

  // The virtual keyboard types US key positions; on another layout those are
  // other letters, so everything goes through wtype there.
  property bool isUsLayout: false
  onIsOskOpenChanged: if (isOskOpen) run(["hyprctl", "getoption", "input:kb_layout", "-j"], function(code, output) {
    var layout = ""
    try { layout = JSON.parse(output).str } catch (e) {}
    if (layout !== "us") { root.isUsLayout = false; return }
    root.run(["hyprctl", "getoption", "input:kb_variant", "-j"], function(code, output) {
      try { root.isUsLayout = JSON.parse(output).str === "" } catch (e) { root.isUsLayout = false }
    })
  })

  function typeText(text) {
    if (!text) return
    if (root.isUsLayout && root.isConnected && CouchModel.isAscii(text)) {
      for (var at = 0; at < text.length; at += 256) root.send({ cmd: "emit_text", text: text.slice(at, at + 256) })
    } else {
      root.run(["wtype", "--", text])
    }
  }

  function pressKey(name) {
    var names = { Enter: "Return", Backspace: "BackSpace" }
    if (!root.send({ cmd: "emit_key", key: name })) root.run(["wtype", "-k", names[name] || name])
  }

  // ------------------------------------------------------------------- media

  readonly property var player: {
    var players = Mpris.players ? Mpris.players.values : []
    var usable = players.filter(function(player) { return player.canControl && player.trackTitle })
    return usable.filter(function(player) { return player.isPlaying })[0] || usable[0] || null
  }

  readonly property var sink: Pipewire.defaultAudioSink
  readonly property var sinks: (Pipewire.nodes ? Pipewire.nodes.values : []).filter(function(node) {
    return node && node.isSink && !node.isStream && node.audio
  })
  PwObjectTracker { objects: root.sinks }

  function sinkList() {
    return root.sinks.map(function(node) { return { id: node.id, name: node.name } })
  }

  function sinkLabel(name) {
    var found = root.sinks.filter(function(node) { return node.name === name })[0]
    return CouchModel.sanitizeText(found ? found.description || found.nickname || found.name : name, 60)
  }

  // --------------------------------------------------------------- launching

  function launchEntry(desktopId) {
    if (!CouchModel.validDesktopId(desktopId)) return
    root.launch(["uwsm-app", "--", "gtk-launch", "--", desktopId + ".desktop"])
  }

  function launchApp(app) {
    if (app.url && CouchModel.validUrl(app.url)) {
      // The name becomes a regular expression in Omarchy's launcher.
      var pattern = app.name.replace(/[^A-Za-z0-9 ]/g, ".")
      root.launch(["omarchy-launch-or-focus-webapp", pattern, app.url])
    } else if (app.desktopId) {
      root.launchEntry(app.desktopId)
    } else if (CouchModel.validArgv(app.command)) {
      root.launch(["uwsm-app", "--"].concat(app.command))
    }
  }

  function launchSteam() { root.launch(["uwsm-app", "--", "steam", "steam://open/bigpicture"]) }

  function launch(argv) {
    root.ifUnlocked(function() {
      root.closeHome()
      Util.execArgv(argv)
    })
  }

  function power(action) {
    var commands = {
      lock: ["omarchy-system-lock"], suspend: ["systemctl", "suspend"],
      reboot: ["omarchy-system", "reboot"], shutdown: ["omarchy-system", "shutdown"]
    }
    if (commands[action]) root.launch(commands[action])
  }

  // -------------------------------------------------------------- Couch Mode

  FileView {
    id: snapshotFile
    path: root.hasDirectories ? root.stateDir + "/snapshot.json" : ""
    printErrors: false
    atomicWrites: true
    property var afterSave: null
    function save(value, done) {
      afterSave = done
      setText(JSON.stringify(value, null, 2) + "\n")
    }
    function finish(isSaved) {
      var done = afterSave
      afterSave = null
      if (done) done(isSaved)
    }
    onSaved: finish(true)
    onSaveFailed: finish(false)
    onLoaded: {
      if (root.hasReadSnapshot) return
      root.hasReadSnapshot = true
      root.resume(CouchModel.snapshotState(text(), root.session))
    }
  }
  property bool hasReadSnapshot: false
  property bool hasDirectories: false

  function resume(found) {
    if (found.state === "none") return
    root.snapshot = found.snapshot
    if (found.state === "resume") {
      root.isCouchActive = true
    } else if (root.config.couch.autoRestoreAfterCrash) {
      root.restoreDesktop()
    } else {
      root.needsRecovery = true
      root.promptKind = "recover"
    }
  }

  // The desktop as it is now. Each part is null if it couldn't be read.
  function survey(done) {
    var now = { text: null, stayAwake: null, barHidden: null, dock: null, monitors: [],
      sink: root.sink ? root.sink.name : "", sinks: root.sinkList() }
    root.run(["omarchy-display-text-size"], function(code, output) {
      if (code === 0) now.text = CouchModel.parseTextSize(output)
      root.run(["omarchy-toggle-idle", "status"], function(code, output) {
        try { now.stayAwake = JSON.parse(output).enabled === true } catch (e) {}
        root.run(["omarchy-toggle-enabled", "bar-off"], function(code) {
          now.barHidden = code === 0
          root.run(["omarchy-dock", "visibility"], function(code, output) {
            if (code === 0) now.dock = output.trim()
            root.run(["hyprctl", "monitors", "-j"], function(code, output) {
              now.monitors = CouchModel.parseMonitors(output)
              done(now)
            })
          })
        })
      })
    })
  }

  function enterCouchMode() {
    if (root.isCouchActive || root.isCouchBusy) return
    // Saving over an unrestored snapshot would lose the desktop it remembers.
    if (root.needsRecovery) { root.restoreDesktop(root.enterCouchMode); return }
    root.isCouchBusy = true
    root.survey(function(now) {
      var built = CouchModel.buildSnapshot(root.config, now, root.session, new Date().toISOString())
      // Written out first: if anything after this goes wrong, the way back
      // is already on disk.
      snapshotFile.save(built.snapshot, function(isSaved) {
        if (!isSaved) {
          root.isCouchBusy = false
          root.announce(root.t("error.snapshotSave"))
          return
        }
        root.snapshot = built.snapshot
        root.isCouchActive = true
        root.runSteps(CouchModel.applySteps(root.config, built.snapshot.previous, now.sinks), function(failed) {
          root.run(["pactl", "get-default-sink"], function(code, output) {
            root.isCouchBusy = false
            var problems = built.skipped.concat(failed)
            // PipeWire quietly keeps the old output when the new one has
            // nothing plugged in, as HDMI does with the TV off.
            if (built.snapshot.previous.sink && problems.indexOf("sink") < 0
                && output.trim() !== root.config.couch.audioSink) problems.push("sink")
            if (problems.length) root.announce(root.t("couch.partial"), problems.map(root.partName).join(", "))
            else root.announce(root.t("couch.on"))
            if (!root.isHomeOpen) root.openHome("home")
          })
        })
      })
    })
  }

  function exitCouchMode() {
    if (root.isCouchActive) root.restoreDesktop()
  }

  function restoreDesktop(done) {
    if (root.isCouchBusy || !root.snapshot) return
    root.isCouchBusy = true
    root.promptKind = ""
    root.survey(function(now) {
      root.runSteps(CouchModel.restoreSteps(root.snapshot, now.sinks, now.monitors), function(failed) {
        if (failed.length) {
          // Still on disk and still active, so leaving can be tried again.
          root.isCouchBusy = false
          root.announce(root.t("couch.restoreFailed"), failed.map(root.partName).join(", "))
          return
        }
        snapshotFile.save(Object.assign({}, root.snapshot, { active: false }), function() {
          root.isCouchBusy = false
          root.isCouchActive = false
          root.needsRecovery = false
          root.snapshot = null
          root.announce(root.t("couch.off"))
          if (done) done()
        })
      })
    })
  }

  // Keeps things as they are and stops offering to restore.
  function dismissRecovery() {
    root.promptKind = ""
    root.needsRecovery = false
    snapshotFile.save(Object.assign({}, root.snapshot, { active: false }), null)
    root.snapshot = null
  }

  function partName(part) {
    var keys = { text: "part.text", stayAwake: "part.idle", barHidden: "part.bar", dock: "part.dock",
      sink: "part.audio", audio: "part.audio", monitors: "part.display", display: "part.display" }
    return root.t(keys[part] || part)
  }

  // ----------------------------------------------------------------- prompt

  function maybePrompt(device) {
    if (!root.config.autoPromptOnConnect || root.wantedMode !== "desktop" || root.promptKind === "recover") return
    root.promptDevice = device.name
    root.promptKind = "device"
  }

  // --------------------------------------------------------------------- ipc

  ShellIpc {
    target: "couch"
    function toggle(): string {
      if (root.isHomeOpen) root.closeHome()
      else root.openHome("home")
      return "ok"
    }
    function open(): string { root.openHome("home"); return "ok" }
    function close(): string { root.closeHome(); return "ok" }
    function enterCouchMode(): string { root.enterCouchMode(); return "ok" }
    function exitCouchMode(): string { root.exitCouchMode(); return root.isCouchBusy ? "ok" : "inactive" }
    function togglePointer(): string { return root.togglePointer() ? "on" : "off" }
    function toggleOsk(): string { root.isOskOpen = !root.isOskOpen; return root.isOskOpen ? "open" : "closed" }
    function openBluetooth(): string { root.openHome("bluetooth"); return "ok" }
    function status(): string {
      return JSON.stringify({
        connected: root.isConnected, mode: root.daemonMode, wantedMode: root.wantedMode, devices: root.deviceCount,
        errors: root.daemonErrors, couchActive: root.isCouchActive, busy: root.isCouchBusy,
        needsRecovery: root.needsRecovery
      })
    }
  }

  Component.onCompleted: {
    root.run(["mkdir", "-p", "-m", "700", root.configDir, root.stateDir], function() { root.hasDirectories = true })
    socket.connected = true
  }
}
