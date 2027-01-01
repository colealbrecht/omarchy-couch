import assert from "node:assert/strict"
import { createRequire } from "node:module"
import { test } from "node:test"

const M = createRequire(import.meta.url)("../../plugin/CouchModel.js")
const plain = (value) => JSON.parse(JSON.stringify(value))

const desktop = (over = {}) => ({
  text: { size: 12, isDefault: true, factor: 1, terminal: 9 },
  stayAwake: false, barHidden: false, dock: "first-app",
  sink: "alsa_output.speaker",
  sinks: [{ id: 60, name: "alsa_output.speaker" }, { id: 57, name: "alsa_output.hdmi" }],
  monitors: M.parseMonitors(JSON.stringify([
    { name: "eDP-1", width: 1920, height: 1080, refreshRate: 60.02, x: 0, y: 0, scale: 1, transform: 0, availableModes: ["1920x1080@60.02Hz"] },
    { name: "HDMI-A-1", width: 3840, height: 2160, refreshRate: 30, x: 1920, y: 0, scale: 1, transform: 0,
      availableModes: ["3840x2160@30.00Hz", "3840x2160@60.00Hz", "1920x1080@60.00Hz"] }])),
  ...over
})
const tvConfig = () => M.normalizeConfig({ couch: {
  textSize: 16, audioSink: "alsa_output.hdmi", display: { output: "HDMI-A-1", mode: "3840x2160@60", scale: 2 } } })

test("sanitizeText keeps markup literal but not control or bidi characters", () => {
  assert.equal(M.sanitizeText('<img src="x">'), '<img src="x">')
  assert.equal(M.sanitizeText("a\n\tb\u202Ec\u0000"), "a b c")
  assert.equal(M.sanitizeText(null), "")
  assert.equal(M.sanitizeText("x".repeat(200), 10), "x".repeat(9) + "…")
  assert.equal(M.sanitizeText("🎮".repeat(5), 3), "🎮🎮…")
})

test("stripMarkup leaves nothing that could be read as a tag or entity", () => {
  for (const hostile of [
    '<img src="https://example.invalid/t">Pad', "<script>alert(1)</script>Pad", "<<b>img src=x>Pad",
    "Pad<img src=x", "&lt;img src=x&gt;Pad", "<a href='x'>Pad</a>", "<\nimg src=x>Pad"]) {
    const clean = M.stripMarkup(hostile)
    assert.doesNotMatch(clean, /[<>&]/, hostile)
    assert.match(clean, /Pad/, hostile)
  }
})

test("safeArtUrl allows only image-bearing schemes", () => {
  assert.equal(M.safeArtUrl("https://i.scdn.co/a"), "https://i.scdn.co/a")
  assert.equal(M.safeArtUrl("file:///tmp/a.png"), "file:///tmp/a.png")
  for (const bad of ["javascript:x", "http://x/", "qrc:/x", "", null]) assert.equal(M.safeArtUrl(bad), "")
})

test("normalizeConfig fills defaults, clamps, and is stable", () => {
  assert.deepEqual(plain(M.normalizeConfig(null)), plain(M.normalizeConfig(M.defaultConfig())))
  const config = M.normalizeConfig({ input: { deadzone: 9, pointerSpeed: "fast" }, couch: { textSize: 99, keepAwake: "no" } })
  assert.equal(config.input.deadzone, 0.6)
  assert.equal(config.input.pointerSpeed, 1400)
  assert.equal(config.couch.textSize, 20)
  assert.equal(config.couch.keepAwake, true)
  assert.equal(M.normalizeConfig({ couch: { textSize: null } }).couch.textSize, null)
  assert.deepEqual(plain(M.normalizeConfig(config)), plain(config))
  assert.deepEqual(plain(M.parseConfig("{broken")), plain(M.normalizeConfig(null)))
})

test("normalizeConfig keeps settings it does not know", () => {
  const config = M.normalizeConfig({ future: 1, input: { later: 2 }, apps: { extra: [3] } })
  assert.equal(config.future, 1)
  assert.equal(config.input.later, 2)
  assert.deepEqual(config.apps.extra, [3])
})

test("normalizeConfig drops unusable apps and devices", () => {
  const config = M.normalizeConfig({
    apps: { streaming: [{ name: "Ok", url: "https://ok.tv/" }, { name: "Bad", url: "javascript:x" }, { url: "https://x" }, 7],
      games: [{ name: "G", command: ["game", "--tv"] }, { name: "H", command: "rm -rf /" }], pinned: ["folio", "../x", 4] },
    devices: { "bt:aa": { role: "remote", name: "R" }, "bt:bb": { role: "king" }, "a b": { role: "remote" } },
    gameWindows: ["^ok$", "("] })
  assert.deepEqual(config.apps.streaming.map(a => a.name), ["Ok"])
  assert.deepEqual(config.apps.games.map(a => a.name), ["G"])
  assert.deepEqual(config.apps.pinned, ["folio"])
  assert.deepEqual(Object.keys(config.devices), ["bt:aa"])
  assert.deepEqual(config.gameWindows, ["^ok$"])
})

test("windowPattern finds a web app's own window and nothing else", () => {
  // Wrapped as omarchy-launch-or-focus does.
  const matches = (app, text) => new RegExp("\\b" + M.windowPattern(app) + "\\b", "i").test(text)
  const [youtube, music, netflix] = M.defaultConfig().apps.streaming
  const classes = ["chrome-www.youtube.com__-Default", "chrome-music.youtube.com__-Default",
    "chrome-www.netflix.com__browse-Default"]
  for (const [index, app] of [youtube, music, netflix].entries()) {
    assert.deepEqual(classes.map(text => matches(app, text)), classes.map((_, at) => at === index), app.name)
    assert.equal(matches(app, app.name + " streaming and web"), false)
  }
  assert.equal(matches(music, "brave-music.youtube.com__-Profile 1"), true)
  assert.equal(matches({ name: "X", url: "https://x.tv?a=1" }, "chrome-x.tv__-Default"), true)
  assert.equal(M.windowPattern({ name: "A+B (TV)", url: "http://tv.local:8096/" }), "A.B .TV.")
})

test("monitor names and modes cannot carry Lua", () => {
  for (const bad of ['x"})os.execute("id")--', "a b", "", "DP-1\n"]) {
    assert.equal(M.validOutput(bad), false)
    assert.equal(M.monitorRule(bad, "1920x1080", "auto", 1, 0), "")
  }
  assert.equal(M.validMode('1920x1080", x = "'), false)
  assert.equal(M.validMode("3840x2160@59.94"), true)
  assert.equal(M.normalizeConfig({ couch: { display: { output: 'a"', mode: "1920x1080" } } }).couch.display, null)
})

test("isGameWindow needs a fullscreen match", () => {
  const patterns = M.defaultConfig().gameWindows
  assert.equal(M.isGameWindow("steam", true, patterns), true)
  assert.equal(M.isGameWindow("steam_app_526870", true, patterns), true)
  assert.equal(M.isGameWindow("steam", false, patterns), false)
  assert.equal(M.isGameWindow("chrome-www.youtube.com__-Default", true, patterns), false)
  assert.equal(M.isGameWindow(undefined, true, patterns), false)
})

test("moveFocus walks uneven rows and skips empty ones", () => {
  const rows = [3, 0, 5, 1]
  assert.deepEqual(M.moveFocus(rows, 0, 2, "down"), { row: 2, column: 2 })
  assert.deepEqual(M.moveFocus(rows, 2, 4, "down"), { row: 3, column: 0 })
  assert.deepEqual(M.moveFocus(rows, 2, 4, "up"), { row: 0, column: 2 })
  assert.deepEqual(M.moveFocus(rows, 0, 0, "up"), { row: 0, column: 0 })
  assert.deepEqual(M.moveFocus(rows, 0, 2, "right"), { row: 0, column: 2 })
  assert.deepEqual(M.moveFocus(rows, 0, 0, "left"), { row: 0, column: 0 })
  assert.deepEqual(M.moveFocus([], 0, 0, "down"), { row: 0, column: 0 })
  assert.deepEqual(M.clampFocus([0, 2], 0, 9), { row: 1, column: 1 })
  assert.deepEqual(M.clampFocus([0, 0], 1, 1), { row: 0, column: 0 })
})

test("keyboard reaches every printable ASCII character and every key", () => {
  const typed = new Set([" "])
  for (const layer of ["lower", "upper", "symbols"]) {
    const rows = M.keyboardRows(layer)
    rows.flat().forEach(key => key.text && [...key.text].forEach(c => typed.add(c)))
    const seen = new Set(["0,0"])
    const queue = [{ row: 0, column: 0 }]
    while (queue.length) {
      const at = queue.pop()
      for (const way of ["up", "down", "left", "right"]) {
        const to = M.moveKey(rows, at.row, at.column, way)
        assert.ok(rows[to.row][to.column])
        if (!seen.has(`${to.row},${to.column}`)) { seen.add(`${to.row},${to.column}`); queue.push(to) }
      }
    }
    assert.equal(seen.size, rows.flat().length, layer)
  }
  for (let code = 32; code < 127; code++) assert.ok(typed.has(String.fromCharCode(code)), String.fromCharCode(code))
})

test("parseTextSize reads Omarchy's report", () => {
  const now = M.parseTextSize("text size: 12 (default) px\ngtk text-scaling-factor: 1.0\nterminal font: 9 pt\n")
  assert.deepEqual(plain(now), { size: 12, isDefault: true, factor: 1, terminal: 9 })
  assert.equal(M.parseTextSize("text size: 16 px\ngtk text-scaling-factor: 1.3636\nterminal font: n/a pt").isDefault, false)
  assert.equal(M.parseTextSize("nope"), null)
  assert.equal(M.isTextSizeRestorable(now), true)
  assert.equal(M.isTextSizeRestorable({ ...now, terminal: 13 }), false)
})

test("entering and leaving Couch Mode are mirror images", () => {
  const config = tvConfig()
  const now = desktop()
  const { snapshot, skipped } = M.buildSnapshot(config, now, "s1", "t")
  assert.deepEqual(skipped, [])
  const applied = M.applySteps(config, snapshot.previous, now.sinks)
  assert.deepEqual(applied.map(s => s.field), ["text", "stayAwake", "barHidden", "dock", "sink", "monitors"])
  assert.deepEqual(applied[4].argv, ["omarchy-audio-output-set-default", "57", "alsa_output.hdmi"])
  assert.match(applied[5].argv[2], /output = "HDMI-A-1", mode = "3840x2160@60", position = "auto", scale = 2/)

  const restored = M.restoreSteps(plain(snapshot), now.sinks, now.monitors)
  assert.deepEqual(restored.map(s => s.field), applied.map(s => s.field).reverse())
  assert.match(restored[0].argv[2], /output = "HDMI-A-1", mode = "3840x2160@30.00", position = "1920x0", scale = 1/)
  assert.deepEqual(restored.slice(1).map(s => s.argv), [
    ["omarchy-audio-output-set-default", "60", "alsa_output.speaker"],
    ["omarchy-dock", "visibility", "first-app"], ["omarchy-toggle-bar", "off"],
    ["omarchy-toggle-idle", "allow-idle"], ["omarchy-display-text-size", "reset"]])
})

test("what was already so is not changed, and stays so afterwards", () => {
  const now = desktop({ stayAwake: true, barHidden: true, dock: "off", text: { size: 14, isDefault: false, factor: 1.1818, terminal: 11 } })
  const config = M.normalizeConfig({ couch: { textSize: 16 } })
  const { snapshot } = M.buildSnapshot(config, now, "s", "t")
  assert.deepEqual(M.applySteps(config, snapshot.previous, now.sinks).map(s => s.field), ["text"])
  const argv = M.restoreSteps(snapshot, now.sinks, now.monitors).map(s => s.argv)
  assert.deepEqual(argv, [["omarchy-dock", "visibility", "off"], ["omarchy-toggle-bar", "on"],
    ["omarchy-toggle-idle", "stay-awake"], ["omarchy-display-text-size", "14"],
    ["gsettings", "set", "org.gnome.desktop.interface", "text-scaling-factor", "1.1818"]])
})

test("a missing TV or sink is skipped and named", () => {
  const now = desktop()
  now.sinks = now.sinks.slice(0, 1)
  now.monitors = now.monitors.slice(0, 1)
  const config = tvConfig()
  const { snapshot, skipped } = M.buildSnapshot(config, now, "s", "t")
  assert.deepEqual(skipped, ["audio", "display"])
  assert.ok(!M.applySteps(config, snapshot.previous, now.sinks).some(s => ["sink", "monitors"].includes(s.field)))
})

test("hardware unplugged during Couch Mode does not block the way out", () => {
  const { snapshot } = M.buildSnapshot(tvConfig(), desktop(), "s", "t")
  const steps = M.restoreSteps(snapshot, [], desktop().monitors.slice(0, 1))
  assert.ok(!steps.some(s => s.field === "sink"))
  assert.doesNotMatch(steps[0].argv[2], /HDMI/)
  assert.match(steps[0].argv[2], /eDP-1/)
})

test("switched-off parts of Couch Mode are neither saved nor changed", () => {
  const config = M.normalizeConfig({ couch: { textSize: null, keepAwake: false, hideBar: false, hideDock: false } })
  const { snapshot } = M.buildSnapshot(config, desktop(), "s", "t")
  assert.deepEqual(snapshot.previous, {})
  assert.deepEqual(M.applySteps(config, {}, []), [])
  assert.deepEqual(M.restoreSteps(snapshot, [], []), [])
})

test("a tampered snapshot cannot run anything else", () => {
  const steps = M.restoreSteps({ active: true, previous: {
    dock: "; rm -rf /", sink: "$(id)", barHidden: "x", text: { size: "9; id" },
    monitors: [{ name: "eDP-1", mode: '1x1"})', x: 0, y: 0 }] } }, desktop().sinks, desktop().monitors)
  assert.deepEqual(steps, [])
})

test("snapshotState tells a shell restart from a lost session", () => {
  const text = JSON.stringify({ active: true, session: "abc", previous: {} })
  assert.equal(M.snapshotState(text, "abc").state, "resume")
  assert.equal(M.snapshotState(text, "def").state, "recover")
  assert.equal(M.snapshotState(JSON.stringify({ active: false }), "abc").state, "none")
  assert.equal(M.snapshotState("", "abc").state, "none")
})

test("display choices offer each resolution once, and keep an unplugged TV", () => {
  const monitors = desktop().monitors
  assert.deepEqual(M.displayChoices(monitors[1]).map(c => [c.mode, c.scale]), [["3840x2160@60.00", 2], ["1920x1080@60.00", 1]])
  const saved = { output: "DP-9", mode: "1920x1080", scale: 1, focus: true }
  const profiles = M.displayProfiles(monitors, saved)
  assert.equal(profiles[0], null)
  assert.deepEqual(profiles.at(-1), saved)
})

test("parseBluetoothDevices keeps hostile names literal and drops bad addresses", () => {
  const devices = M.parseBluetoothDevices(JSON.stringify([
    { address: "AA:BB:CC:DD:EE:FF", label: '<img src="x">', paired: true, connected: false, battery: 80, icon: "input-gaming" },
    { address: "--help", label: "x" }, null]))
  assert.equal(devices.length, 1)
  assert.equal(devices[0].name, '<img src="x">')
  assert.equal(devices[0].id, "bt:aa:bb:cc:dd:ee:ff")
  assert.deepEqual(M.parseBluetoothDevices("oops"), [])
})

test("togglePinned adds, removes, and refuses odd ids", () => {
  assert.deepEqual(M.togglePinned(["a"], "b"), ["a", "b"])
  assert.deepEqual(M.togglePinned(["a", "b"], "a"), ["b"])
  assert.deepEqual(M.togglePinned(["a"], "../b"), ["a"])
})
