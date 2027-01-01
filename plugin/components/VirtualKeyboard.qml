import QtQuick
import qs.Commons
import qs.Commons as Commons
import "../CouchModel.js" as CouchModel

// A grid of keys walked with the D-pad. Over the desktop it types into the
// focused window; in Couch Home it edits the search. It only says what was
// pressed, so it doesn't know which.
Item {
  id: root

  property var service
  property real u: 1
  // Off in the search, which has a text line of its own.
  property bool canCompose: true
  readonly property bool isComposing: canCompose && service && service.config.osk.compose

  property string keyLayer: "lower"
  property string draft: ""
  property int row: 2
  property int column: 0
  readonly property var rows: {
    var all = CouchModel.keyboardRows(keyLayer)
    if (!canCompose) all[all.length - 1] = all[all.length - 1].filter(function(key) { return key.action !== "compose" })
    return all
  }

  signal typed(string text)
  signal keyPressed(string name)
  signal closed()

  implicitWidth: Math.round(900 * u)
  implicitHeight: keys.implicitHeight + (draftLine.visible ? draftLine.height + keys.spacing : 0)

  // Keys stand where they stand on a keyboard, in any language.
  LayoutMirroring.enabled: false
  LayoutMirroring.childrenInherit: true

  function reset() {
    keyLayer = "lower"
    draft = ""
    row = 2
    column = 0
  }

  function setKeyLayer(next) {
    keyLayer = next
    if (row >= rows.length) row = rows.length - 1
    column = Math.min(column, rows[row].length - 1)
  }

  function type(text) {
    if (root.isComposing) root.draft += text
    else root.typed(text)
    // Shift holds for one letter, as on a phone.
    if (root.keyLayer === "upper" && text.length === 1) root.setKeyLayer("lower")
  }

  function act(action) {
    switch (action) {
    case "shift": root.setKeyLayer(root.keyLayer === "upper" ? "lower" : "upper"); break
    case "symbols": root.setKeyLayer(root.keyLayer === "symbols" ? "lower" : "symbols"); break
    case "space": root.type(" "); break
    case "backspace":
      if (root.isComposing && root.draft) root.draft = Array.from(root.draft).slice(0, -1).join("")
      else root.keyPressed("Backspace")
      break
    case "submit":
      if (root.isComposing && root.draft) root.typed(root.draft)
      root.draft = ""
      root.keyPressed("Enter")
      break
    case "compose":
      root.draft = ""
      root.service.updateConfig(function(next) { next.osk.compose = !next.osk.compose })
      break
    case "close": root.closed(); break
    }
  }

  function press(key) {
    if (key.text) root.type(key.text)
    else root.act(key.action)
  }

  function handle(action, isRepeat) {
    if (/^nav_/.test(action)) {
      var to = CouchModel.moveKey(rows, row, column, action.slice(4))
      row = to.row
      column = to.column
    } else if (action === "accept") {
      root.press(rows[row][column])
    } else if (action === "back") {
      root.closed()
    } else if (["shift", "symbols", "space", "backspace", "submit"].indexOf(action) >= 0) {
      root.act(action)
    } else {
      return false
    }
    return true
  }

  function label(key) {
    if (key.text) return key.text
    if (key.action === "symbols" && root.keyLayer === "symbols") return root.service.t("osk.letters")
    if (key.action === "compose") return root.service.t(root.isComposing ? "osk.compose" : "osk.direct")
    return root.service.t("osk." + key.action)
  }

  Rectangle {
    id: draftLine
    visible: root.isComposing
    width: parent.width
    height: Math.round(56 * root.u)
    radius: Style.cornerRadius
    color: Util.alpha(Commons.Color.menu.text, 0.08)
    PlainText {
      anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: Math.round(16 * root.u) }
      text: root.draft || (root.service ? root.service.t("osk.placeholder") : "")
      opacity: root.draft ? 1 : 0.5
      elide: Text.ElideLeft
      font.pixelSize: Math.round(24 * root.u)
    }
  }

  Column {
    id: keys
    anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
    spacing: Math.round(8 * root.u)

    Repeater {
      model: root.rows
      Row {
        id: keyRow
        required property var modelData
        required property int index
        readonly property real units: modelData.reduce(function(sum, key) { return sum + (key.width || 1) }, 0)
        readonly property real unit: (keys.width - keys.spacing * (modelData.length - 1)) / units
        spacing: keys.spacing

        Repeater {
          model: keyRow.modelData
          Rectangle {
            id: key
            required property var modelData
            required property int index
            readonly property bool isCurrent: keyRow.index === root.row && index === root.column
            readonly property bool isOn: (modelData.action === "shift" && root.keyLayer === "upper")
              || (modelData.action === "symbols" && root.keyLayer === "symbols")
            width: keyRow.unit * (modelData.width || 1)
            height: Math.round(54 * root.u)
            radius: Style.cornerRadius
            // No animation: the cursor moves faster than one could finish.
            color: isCurrent ? Commons.Color.accent : Util.alpha(Commons.Color.menu.text, isOn ? 0.28 : modelData.action ? 0.14 : 0.08)
            PlainText {
              anchors.centerIn: parent
              width: Math.min(implicitWidth, parent.width - 4)
              text: root.service ? root.label(key.modelData) : ""
              color: key.isCurrent ? Commons.Color.background : Commons.Color.menu.text
              font.pixelSize: Math.round((key.modelData.text && key.modelData.text.length === 1 ? 25 : 18) * root.u)
              font.bold: key.isCurrent
            }
            MouseArea {
              anchors.fill: parent
              cursorShape: Qt.PointingHandCursor
              onClicked: {
                root.row = keyRow.index
                root.column = key.index
                root.press(key.modelData)
              }
            }
          }
        }
      }
    }
  }
}
