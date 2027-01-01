import QtQuick
import qs.Commons
import qs.Commons as Commons

// What the buttons do here, named as they are on the device in hand.
Row {
  id: root

  property real u: 1
  property string family: ""
  // [{ button: "accept", label: "Select" }]
  property var hints: []

  readonly property var names: ({
    xbox: { accept: "A", back: "B", context: "X", search: "Y", settings: "☰", backspace: "X", space: "Y", shift: "LB", symbols: "RB", submit: "☰", adjust: "◀ ▶" },
    playstation: { accept: "✕", back: "○", context: "□", search: "△", settings: "☰", backspace: "□", space: "△", shift: "L1", symbols: "R1", submit: "☰", adjust: "◀ ▶" },
    nintendo: { accept: "A", back: "B", context: "X", search: "Y", settings: "+", backspace: "X", space: "Y", shift: "L", symbols: "R", submit: "+", adjust: "◀ ▶" },
    remote: { accept: "OK", back: "↩", settings: "☰", symbols: "☰", adjust: "◀ ▶" },
    keyboard: { accept: "Enter", back: "Esc", context: "F3", search: "/", settings: "F2", adjust: "← →" }
  })
  readonly property var current: names[family === "generic" ? "xbox" : family] || names.keyboard

  spacing: Math.round(28 * u)

  Repeater {
    // A button the device doesn't have isn't worth a hint.
    model: root.hints.filter(function(hint) { return !!root.current[hint.button] })

    Row {
      id: hint
      required property var modelData
      spacing: Math.round(10 * root.u)

      Rectangle {
        height: Math.round(32 * root.u)
        width: Math.max(height, name.implicitWidth + Math.round(18 * root.u))
        radius: height / 2
        color: Util.alpha(Commons.Color.menu.text, 0.14)
        PlainText {
          id: name
          anchors.centerIn: parent
          text: root.current[hint.modelData.button]
          font.pixelSize: Math.round(17 * root.u)
          font.bold: true
        }
      }
      PlainText {
        anchors.verticalCenter: parent.verticalCenter
        text: hint.modelData.label
        opacity: 0.8
        font.pixelSize: Math.round(18 * root.u)
      }
    }
  }
}
