import QtQuick
import qs.Commons
import "../CouchModel.js" as CouchModel

// Left and right change a setting, and OK flips or applies it. The first
// group acts at once; the second is what Couch Mode will do.
Item {
  id: root

  property var service
  property real u: 1
  property int current: 0
  property var now: null
  property var themes: []
  property string theme: ""

  readonly property var hints: !service ? [] : [
    { button: "adjust", label: service.t("hint.adjust") },
    { button: "accept", label: service.t("hint.select") },
    { button: "back", label: service.t("hint.back") }
  ]

  function refresh() {
    root.service.survey(function(now) { root.now = now })
  }

  function open(row) {
    root.refresh()
    root.service.run(["omarchy-theme-list"], function(code, output) {
      root.themes = output.split("\n").map(function(name) { return name.trim() }).filter(Boolean)
      root.service.run(["omarchy-theme-current"], function(code, output) { root.theme = output.trim() })
    })
    root.current = row === "theme" ? root.rows.map(function(setting) { return setting.id }).indexOf("theme") : 0
  }

  function act(argv) {
    root.service.run(argv, root.refresh)
  }

  function change(key, value) {
    root.service.updateConfig(function(next) { next.couch[key] = value })
  }

  function onOff(value) {
    return value === null || value === undefined ? root.service.t("value.unknown") : root.service.t(value ? "value.on" : "value.off")
  }

  // A switch: either direction or OK flips it.
  function toggle(id, label, value, flip) {
    return { id: id, label: root.service.t(label), value: root.onOff(value), accept: flip, adjust: flip }
  }

  readonly property var textSizes: [9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20]

  readonly property var rows: {
    if (!service) return []
    var t = service.t
    var config = service.config
    var audio = service.sink ? service.sink.audio : null
    var sinkNames = service.sinks.map(function(node) { return node.name })
    var size = now && now.text ? now.text.size : 0
    var profiles = CouchModel.displayProfiles(now ? now.monitors : [], config.couch.display)
    var profileKeys = profiles.map(CouchModel.displayKey)
    function pixels(value) { return t("value.pixels").arg(I18n.formatNumber(value)) }

    return [
      { id: "volume", section: t("settings.now"), label: t("settings.volume"),
        value: audio ? t("value.percent").arg(I18n.formatNumber(Math.round(audio.volume * 100))) : t("value.unknown"),
        progress: audio ? audio.volume : 0,
        adjust: function(delta) { if (audio) audio.volume = Math.max(0, Math.min(1, audio.volume + delta * 0.05)) },
        accept: function() { if (audio) audio.muted = !audio.muted } },
      toggle("mute", "settings.mute", audio ? audio.muted : null, function() { if (audio) audio.muted = !audio.muted }),
      { id: "output", label: t("settings.output"), value: service.sink ? service.sinkLabel(service.sink.name) : t("value.unknown"),
        adjust: function(delta) {
          var next = CouchModel.stepChoice(sinkNames, root.service.sink ? root.service.sink.name : "", delta)
          var node = root.service.sinks.filter(function(node) { return node.name === next })[0]
          if (node) root.act(["omarchy-audio-output-set-default", String(node.id), node.name])
        } },
      { id: "text", label: t("settings.textSize"), value: size ? pixels(size) : t("value.unknown"),
        adjust: function(delta) {
          if (size) root.act(["omarchy-display-text-size", String(CouchModel.stepChoice(root.textSizes, size, delta))])
        } },
      toggle("awake", "settings.awake", now ? now.stayAwake : null, function() {
        root.act(["omarchy-toggle-idle", root.now && root.now.stayAwake ? "allow-idle" : "stay-awake"]) }),
      toggle("bar", "settings.bar", now ? now.barHidden === false : null, function() {
        root.act(["omarchy-toggle-bar", root.now && root.now.barHidden ? "off" : "on"]) }),
      toggle("dock", "settings.dock", now && now.dock ? now.dock !== "hidden" && now.dock !== "off" : null, function() {
        root.act(["omarchy-dock", "visibility", root.now && (root.now.dock === "hidden" || root.now.dock === "off") ? "first-app" : "hidden"]) }),
      { id: "theme", label: t("settings.theme"), value: CouchModel.sanitizeText(theme, 40) || t("value.unknown"),
        // Switching takes a moment, so choose first and apply with OK.
        adjust: function(delta) { root.theme = CouchModel.stepChoice(root.themes, root.theme, delta) },
        accept: function() { if (root.themes.indexOf(root.theme) >= 0) root.service.run(["omarchy-theme-set", root.theme], null, 60000) } },

      { id: "couchText", section: t("settings.couch"), label: t("settings.couchText"),
        value: config.couch.textSize === null ? t("value.unchanged") : pixels(config.couch.textSize),
        adjust: function(delta) { root.change("textSize", CouchModel.stepChoice([null].concat(root.textSizes), config.couch.textSize, delta)) } },
      { id: "couchAudio", label: t("settings.couchAudio"),
        value: config.couch.audioSink ? service.sinkLabel(config.couch.audioSink) : t("value.unchanged"),
        adjust: function(delta) {
          var choices = [""].concat(sinkNames)
          // One that is unplugged now stays on the list, or it would be lost.
          if (choices.indexOf(config.couch.audioSink) < 0) choices.push(config.couch.audioSink)
          root.change("audioSink", CouchModel.stepChoice(choices, config.couch.audioSink, delta))
        } },
      { id: "couchDisplay", label: t("settings.couchDisplay"),
        value: config.couch.display ? CouchModel.displayKey(config.couch.display) : t("value.unchanged"),
        adjust: function(delta) {
          var next = CouchModel.stepChoice(profileKeys, CouchModel.displayKey(config.couch.display), delta)
          root.change("display", profiles[profileKeys.indexOf(next)])
        } },
      toggle("couchAwake", "settings.couchAwake", config.couch.keepAwake, function() { root.change("keepAwake", !config.couch.keepAwake) }),
      toggle("couchBar", "settings.couchBar", config.couch.hideBar, function() { root.change("hideBar", !config.couch.hideBar) }),
      toggle("couchDock", "settings.couchDock", config.couch.hideDock, function() { root.change("hideDock", !config.couch.hideDock) }),

      Object.assign(toggle("prompt", "settings.prompt", config.autoPromptOnConnect, function() {
        root.service.updateConfig(function(next) { next.autoPromptOnConnect = !next.autoPromptOnConnect }) }),
        { section: t("settings.input") }),
      toggle("rumble", "settings.rumble", config.input.rumble, function() {
        root.service.updateConfig(function(next) { next.input.rumble = !next.input.rumble }) })
    ]
  }

  function handle(action, isRepeat) {
    var setting = rows[current]
    switch (action) {
    case "nav_up": current = Math.max(0, current - 1); return true
    case "nav_down": current = Math.min(rows.length - 1, current + 1); return true
    case "nav_left":
    case "nav_right":
      // Held down, a switch would flicker between on and off.
      if (isRepeat && setting.accept === setting.adjust) return true
      setting.adjust(action === "nav_left" ? -1 : 1)
      return true
    case "accept": (setting.accept || function() { setting.adjust(1) })(); return true
    }
    return false
  }

  ListView {
    id: list
    anchors.fill: parent
    anchors.margins: Math.round(10 * root.u)
    clip: true
    interactive: false
    // Keeps the ring around the first and last rows inside the clip.
    header: Item { width: 1; height: Math.round(10 * root.u) }
    footer: Item { width: 1; height: Math.round(10 * root.u) }
    spacing: Math.round(12 * root.u)
    // By number: the rows are rebuilt at every change, the view needn't be.
    model: root.rows.length
    currentIndex: root.current
    highlightMoveDuration: Style.duration(160)
    highlightRangeMode: ListView.ApplyRange
    preferredHighlightBegin: height * 0.25
    preferredHighlightEnd: height * 0.75
    delegate: Column {
      id: entry
      required property int index
      readonly property var setting: root.rows[index] || ({})
      width: list.width
      spacing: Math.round(10 * root.u)
      PlainText {
        visible: !!entry.setting.section
        width: parent.width
        topPadding: entry.index > 0 ? Math.round(18 * root.u) : 0
        text: entry.setting.section || ""
        opacity: 0.6
        font.pixelSize: Math.round(20 * root.u)
      }
      SettingRow {
        x: Math.round(8 * root.u)
        width: parent.width - 2 * x
        u: root.u
        label: entry.setting.label || ""
        value: entry.setting.value || ""
        progress: entry.setting.progress === undefined ? -1 : entry.setting.progress
        isAdjustable: entry.setting.accept !== entry.setting.adjust
        isCurrent: entry.index === root.current
        onActivated: { root.current = entry.index; root.handle("accept", false) }
      }
    }
  }
}
