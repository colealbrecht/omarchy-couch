import QtQuick
import qs.Commons
import qs.Commons as Commons

// A labelled value, and a bar under it when the value is a share of a whole.
Item {
  id: root
  property real u: 1
  property string label: ""
  property string value: ""
  property real progress: -1
  property bool isCurrent: false
  property bool isAdjustable: false
  signal activated()

  height: Math.round(68 * u)

  Rectangle {
    anchors.fill: parent
    radius: Style.cornerRadius
    color: Util.alpha(Commons.Color.menu.text, root.isCurrent ? 0.12 : 0.05)
  }
  PlainText {
    anchors { left: parent.left; verticalCenter: parent.verticalCenter; leftMargin: Math.round(20 * root.u) }
    width: parent.width * 0.5
    text: root.label
    font.pixelSize: Math.round(23 * root.u)
  }
  PlainText {
    anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: Math.round(20 * root.u) }
    width: parent.width * 0.42
    horizontalAlignment: Text.AlignRight
    text: root.isCurrent && root.isAdjustable ? "◀  " + root.value + "  ▶" : root.value
    color: root.isCurrent ? Commons.Color.accent : Commons.Color.menu.text
    font.pixelSize: Math.round(23 * root.u)
  }
  Rectangle {
    visible: root.progress >= 0
    anchors { left: parent.left; bottom: parent.bottom }
    width: parent.width * Math.max(0, Math.min(1, root.progress))
    height: Math.max(2, Math.round(4 * root.u))
    color: Commons.Color.accent
  }
  FocusRing { isShown: root.isCurrent; u: root.u }
  MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.activated() }
}
