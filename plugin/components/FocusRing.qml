import QtQuick
import qs.Commons
import qs.Commons as Commons

// The frame around whatever the next press will act on. Solid accent, outside
// the item, so it reads from across the room on any theme.
Rectangle {
  property bool isShown: false
  property real u: 1

  anchors.fill: parent
  anchors.margins: -Math.round(6 * u)
  radius: Style.cornerRadius > 0 ? Style.cornerRadius + Math.round(6 * u) : 0
  color: "transparent"
  border.width: Math.max(2, Math.round(4 * u))
  border.color: Commons.Color.accent
  opacity: isShown ? 1 : 0
  Behavior on opacity { NumberAnimation { duration: Style.duration(120); easing.type: Easing.OutCubic } }
}
