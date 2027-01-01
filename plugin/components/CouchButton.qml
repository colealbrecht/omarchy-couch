import QtQuick
import qs.Commons
import qs.Commons as Commons

Rectangle {
  id: root
  property real u: 1
  property string text: ""
  property bool isCurrent: false
  signal activated()

  width: Math.max(Math.round(120 * u), label.implicitWidth + Math.round(36 * u))
  height: Math.round(52 * u)
  radius: Style.cornerRadius
  color: isCurrent ? Commons.Color.accent : Util.alpha(Commons.Color.menu.text, 0.12)
  PlainText {
    id: label
    anchors.centerIn: parent
    text: root.text
    color: root.isCurrent ? Commons.Color.background : Commons.Color.menu.text
    font.pixelSize: Math.round(20 * root.u)
    font.bold: root.isCurrent
  }
  MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.activated() }
}
