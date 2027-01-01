import QtQuick
import Quickshell
import qs.Commons
import qs.Commons as Commons
import qs.Ui
import "../CouchModel.js" as CouchModel

// Rails of things to open. Left and right along one, up and down between.
Item {
  id: root

  property var service
  property real u: 1
  property int row: 0
  property int column: 0
  property string query: ""
  readonly property bool isSearching: service && service.isTyping

  signal viewRequested(string view)
  signal confirmRequested(string message, var action)

  readonly property var hints: !service ? [] : [
    { button: "accept", label: service.t("hint.select") },
    { button: "back", label: service.t(query ? "hint.close" : "hint.back") },
    { button: "context", label: service.t("hint.pin") },
    { button: "search", label: service.t("hint.search") },
    { button: "settings", label: service.t("hint.settings") }
  ]

  readonly property var entries: DesktopEntries.applications ? DesktopEntries.applications.values : []
  readonly property var visibleEntries: entries.filter(function(entry) { return entry && !entry.noDisplay && entry.name })
    // They come in no fixed order, and a tile should stay where it was.
    .sort(function(a, b) { return a.name.localeCompare(b.name) })

  function entryTile(entry) {
    return {
      id: "app:" + entry.id, title: CouchModel.sanitizeText(entry.name, 60), glyph: "󰀻",
      image: root.iconFor(entry), pin: entry.id, run: function() { root.service.launchEntry(entry.id) }
    }
  }

  function iconFor(entry) {
    var icon = String(entry.icon || "")
    if (icon.charAt(0) === "/") return Util.fileUrl(icon)
    return icon ? Quickshell.iconPath(icon, true) : ""
  }

  function appTile(app) {
    var glyphs = { YouTube: "󰗃", "YouTube Music": "󰝚", Netflix: "󰝆", Plex: "󰚺" }
    return { id: "custom:" + app.name, title: app.name, glyph: glyphs[app.name] || (app.url ? "󰖟" : "󰊗"),
      run: function() { root.service.launchApp(app) } }
  }

  function confirmTile(action, glyph) {
    return { id: action, title: service.t("tile." + action), glyph: glyph, run: function() {
      root.confirmRequested(root.service.t("confirm." + action), function() { root.service.power(action) })
    } }
  }

  readonly property var rails: {
    if (!service) return []
    var t = service.t
    if (query) {
      var wanted = query.toLowerCase()
      var found = visibleEntries.filter(function(entry) { return entry.name.toLowerCase().indexOf(wanted) >= 0 })
      found.sort(function(a, b) {
        return (a.name.toLowerCase().indexOf(wanted) - b.name.toLowerCase().indexOf(wanted)) || a.name.localeCompare(b.name)
      })
      return [{ title: t("rail.results"), tiles: found.slice(0, 24).map(entryTile) }]
    }

    var list = []
    var player = service.player
    if (player) {
      var playing = [{
        id: "playing", title: CouchModel.sanitizeText(player.trackTitle, 80),
        subtitle: CouchModel.sanitizeText(player.trackArtist, 80), glyph: player.isPlaying ? "󰏤" : "󰐊",
        image: CouchModel.safeArtUrl(player.trackArtUrl), isArt: true,
        run: function() { if (player.canTogglePlaying) player.togglePlaying() }
      }]
      if (player.canGoPrevious) playing.push({ id: "previous", title: t("media.previous"), glyph: "󰒮", run: function() { player.previous() } })
      if (player.canGoNext) playing.push({ id: "next", title: t("media.next"), glyph: "󰒭", run: function() { player.next() } })
      list.push({ title: t("rail.playing"), tiles: playing })
    }

    var games = []
    if (visibleEntries.some(function(entry) { return entry.id === "steam" }))
      games.push({ id: "bigpicture", title: t("tile.bigPicture"), glyph: "󰓓", run: service.launchSteam })
    games = games.concat(service.config.apps.games.map(appTile), visibleEntries.filter(function(entry) {
      return entry.id !== "steam" && Array.from(entry.categories || []).indexOf("Game") >= 0
    }).map(entryTile))
    list.push({ title: t("rail.games"), tiles: games.slice(0, 40) })

    list.push({ title: t("rail.streaming"), tiles: service.config.apps.streaming
      .filter(function(app) { return app.url !== "" }).map(appTile)
      .concat([{ id: "browser", title: t("tile.browser"), glyph: "󰖟", run: function() { root.service.launch(["omarchy-launch-browser"]) } }]) })

    list.push({ title: t("rail.apps"), tiles: service.config.apps.pinned.map(function(id) {
      return root.visibleEntries.filter(function(entry) { return entry.id === id })[0]
    }).filter(Boolean).map(entryTile) })

    var system = []
    if (service.needsRecovery) system.push({ id: "restore", title: t("tile.restore"), glyph: "󰑐", run: function() { root.service.restoreDesktop() } })
    system.push(
      service.isCouchActive
        ? { id: "couch", title: t("tile.exitCouch"), glyph: "󰠻", run: service.exitCouchMode }
        : { id: "couch", title: t("tile.enterCouch"), glyph: "󰔂", run: service.enterCouchMode },
      { id: "settings", title: t("tile.settings"), glyph: "󰒓", run: function() { root.viewRequested("settings") } },
      { id: "bluetooth", title: t("tile.bluetooth"), glyph: "󰂯", run: function() { root.viewRequested("bluetooth") } },
      { id: "keyboard", title: t("tile.keyboard"), glyph: "󰌌", run: function() { root.service.closeHome(); root.service.isOskOpen = true } },
      { id: "pointer", title: t("tile.pointer"), glyph: "󰳽", run: function() { root.service.closeHome(); root.service.isPointerOn = true } },
      { id: "theme", title: t("tile.theme"), glyph: "󰏘", run: function() { root.viewRequested("theme") } },
      { id: "lock", title: t("tile.lock"), glyph: "󰌾", run: function() { root.service.power("lock") } },
      { id: "suspend", title: t("tile.suspend"), glyph: "󰤄", run: function() { root.service.power("suspend") } },
      confirmTile("reboot", "󰜉"), confirmTile("shutdown", "󰐥"))
    list.push({ title: t("rail.system"), tiles: system })
    return list.filter(function(rail) { return rail.tiles.length > 0 })
  }
  readonly property var lengths: rails.map(function(rail) { return rail.tiles.length })
  onLengthsChanged: settle()
  onQueryChanged: { row = 0; column = 0 }

  function settle() {
    var to = CouchModel.clampFocus(lengths, row, column)
    row = to.row
    column = to.column
  }

  PointerMoveGate { id: gate; referenceItem: root }

  function reset() {
    gate.reset()
    query = ""
    row = 0
    column = 0
  }

  function currentTile() {
    return rails[row] ? rails[row].tiles[column] : null
  }

  function handle(action, isRepeat) {
    gate.reset()
    if (/^nav_/.test(action)) {
      var to = CouchModel.moveFocus(lengths, row, column, action.slice(4))
      row = to.row
      column = to.column
      return true
    }
    switch (action) {
    case "tab_prev":
    case "tab_next":
      var jump = CouchModel.moveFocus(lengths, row, 0, action === "tab_prev" ? "up" : "down")
      row = jump.row
      column = 0
      return true
    case "accept":
      var tile = root.currentTile()
      if (tile) tile.run()
      return true
    case "context":
      var pinned = root.currentTile()
      if (pinned && pinned.pin) root.service.updateConfig(function(next) {
        next.apps.pinned = CouchModel.togglePinned(next.apps.pinned, pinned.pin)
      })
      return true
    case "back":
      if (!root.query) return false
      root.query = ""
      return true
    }
    return false
  }

  PlainText {
    id: searchLine
    visible: root.query !== "" || root.isSearching
    width: parent.width
    text: root.query || (root.service ? root.service.t("home.search") : "")
    opacity: root.query ? 1 : 0.5
    font.pixelSize: Math.round(34 * root.u)
  }

  PlainText {
    visible: root.query !== "" && root.lengths.length === 0
    anchors { top: searchLine.bottom; topMargin: Math.round(30 * root.u) }
    width: parent.width
    text: root.service ? root.service.t("home.noResults").arg(root.query) : ""
    opacity: 0.7
    font.pixelSize: Math.round(24 * root.u)
  }

  Flickable {
    id: scroller
    readonly property real railHeight: Math.round(240 * root.u)
    anchors.fill: parent
    anchors.topMargin: searchLine.visible ? searchLine.height + Math.round(16 * root.u) : 0
    contentHeight: railHeight * root.rails.length
    interactive: false
    clip: true
    // The rail above stays in sight, to show there is a way back up.
    contentY: Math.max(0, Math.min(contentHeight - height, (root.row - 1) * railHeight))
    Behavior on contentY {
      NumberAnimation { duration: Style.duration(180); easing.type: Easing.Bezier; easing.bezierCurve: Style.easeOut }
    }

    Column {
      width: scroller.width
      Repeater {
        model: root.rails
        Item {
          id: rail
          required property var modelData
          required property int index
          readonly property bool isCurrent: index === root.row
          readonly property int wanted: isCurrent ? root.column : -1
          width: scroller.width
          height: scroller.railHeight
          onWantedChanged: if (wanted >= 0) tiles.currentIndex = wanted

          PlainText {
            id: heading
            x: Math.round(14 * root.u)
            width: parent.width - 2 * x
            text: rail.modelData.title
            opacity: rail.isCurrent ? 1 : 0.6
            font.pixelSize: Math.round(22 * root.u)
            Behavior on opacity { NumberAnimation { duration: Style.duration(120) } }
          }
          ListView {
            id: tiles
            anchors { left: parent.left; right: parent.right; top: heading.bottom; bottom: parent.bottom }
            orientation: ListView.Horizontal
            interactive: false
            // Room for the ring and the scale at either end.
            leftMargin: Math.round(14 * root.u)
            rightMargin: leftMargin
            spacing: Math.round(22 * root.u)
            highlightFollowsCurrentItem: true
            highlightRangeMode: ListView.ApplyRange
            preferredHighlightBegin: Math.round(270 * root.u)
            preferredHighlightEnd: width - Math.round(270 * root.u)
            highlightMoveDuration: Style.duration(180)
            highlightMoveVelocity: -1
            model: rail.modelData.tiles
            Component.onCompleted: currentIndex = Math.max(0, rail.wanted)
            delegate: Item {
              id: slot
              required property var modelData
              required property int index
              width: card.width
              height: tiles.height
              z: card.isCurrent ? 1 : 0
              TileCard {
                id: card
                anchors.verticalCenter: parent.verticalCenter
                u: root.u
                pointerGate: gate
                width: Math.round((slot.modelData.isArt ? 420 : 250) * root.u)
                title: slot.modelData.title
                subtitle: slot.modelData.subtitle || ""
                glyph: slot.modelData.glyph || ""
                imageSource: slot.modelData.image || ""
                isArt: slot.modelData.isArt === true
                isPinned: !!slot.modelData.pin && root.service.config.apps.pinned.indexOf(slot.modelData.pin) >= 0
                isCurrent: rail.isCurrent && slot.index === root.column
                onHovered: { root.row = rail.index; root.column = slot.index }
                onActivated: root.handle("accept", false)
              }
            }
          }
        }
      }
    }
  }
}
