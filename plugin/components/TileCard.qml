import QtQuick
import qs.Commons
import qs.Commons as Commons

// One thing to open, sized to be read from a sofa.
Item {
  id: root

  property real u: 1
  property string title: ""
  property string subtitle: ""
  property string glyph: ""
  property string imageSource: ""
  // Cover art fills the card; an app's icon sits on it.
  property bool isArt: false
  property bool isCurrent: false
  property bool isPinned: false

  // Tells real pointer movement from the card arriving under a still pointer.
  property var pointerGate: null

  signal hovered()
  signal activated()

  width: Math.round(250 * u)
  height: Math.round(160 * u)
  scale: isCurrent ? 1.04 : 1
  z: isCurrent ? 1 : 0
  Behavior on scale {
    NumberAnimation { duration: Style.duration(160); easing.type: Easing.Bezier; easing.bezierCurve: Style.easeOut }
  }

  Rectangle {
    anchors.fill: parent
    radius: Style.cornerRadius
    color: Commons.Color.menu.background
    border.width: 1
    border.color: Util.alpha(Commons.Color.menu.text, 0.12)
    clip: true

    Rectangle {
      anchors.fill: parent
      radius: parent.radius
      color: Util.alpha(Commons.Color.menu.text, root.isCurrent ? 0.12 : 0.05)
    }

    Image {
      id: picture
      visible: status === Image.Ready
      source: root.imageSource
      asynchronous: true
      fillMode: root.isArt ? Image.PreserveAspectCrop : Image.PreserveAspectFit
      opacity: root.isArt ? 0.35 : 1
      sourceSize.width: root.isArt ? Math.round(root.width) : Math.round(64 * root.u)
      sourceSize.height: root.isArt ? 0 : Math.round(64 * root.u)
      width: root.isArt ? parent.width : Math.round(64 * root.u)
      height: root.isArt ? parent.height : Math.round(64 * root.u)
      x: root.isArt ? 0 : (parent.width - width) / 2
      y: root.isArt ? 0 : Math.round(24 * root.u)
    }

    PlainText {
      visible: !picture.visible || root.isArt
      anchors.horizontalCenter: parent.horizontalCenter
      y: Math.round(26 * root.u)
      text: root.glyph
      color: root.isCurrent ? Commons.Color.accent : Commons.Color.menu.text
      font.pixelSize: Math.round(50 * root.u)
    }

    PlainText {
      visible: root.isPinned
      anchors { top: parent.top; right: parent.right; margins: Math.round(10 * root.u) }
      text: "󰐃"
      opacity: 0.6
      font.pixelSize: Math.round(18 * root.u)
    }

    Column {
      anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: Math.round(12 * root.u) }
      PlainText {
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        text: root.title
        wrapMode: Text.Wrap
        maximumLineCount: root.subtitle ? 1 : 2
        font.pixelSize: Math.round(21 * root.u)
        font.bold: root.isCurrent
      }
      PlainText {
        visible: root.subtitle !== ""
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        text: root.subtitle
        opacity: 0.7
        font.pixelSize: Math.round(16 * root.u)
      }
    }
  }

  FocusRing { isShown: root.isCurrent; u: root.u }

  MouseArea {
    id: mouseArea
    anchors.fill: parent
    hoverEnabled: true
    cursorShape: Qt.PointingHandCursor
    onPositionChanged: function(mouse) { if (root.pointerGate && root.pointerGate.moved(mouseArea, mouse)) root.hovered() }
    onClicked: { root.hovered(); root.activated() }
  }
}
