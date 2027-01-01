import QtQuick
import qs.Commons
import qs.Commons as Commons

// Asks before anything that can't be taken back. Always opens on Cancel, so
// a second press of the button that opened it does nothing.
Item {
  id: root
  property var service
  property real u: 1
  property string message: ""
  property var action: null
  readonly property bool isOpen: action !== null
  property int current: 0

  visible: isOpen

  function ask(message, action) {
    root.message = message
    root.current = 0
    root.action = action
  }

  function cancel() { root.action = null }

  function choose(index) {
    var action = root.action
    root.action = null
    if (index === 1 && action) action()
  }

  function handle(name, isRepeat) {
    if (name === "nav_left") current = 0
    else if (name === "nav_right") current = 1
    else if (name === "accept") choose(current)
    else if (name === "back") cancel()
    return true
  }

  Rectangle {
    anchors.fill: parent
    color: Util.alpha(Commons.Color.background, 0.75)
    MouseArea { anchors.fill: parent; onClicked: root.cancel() }
  }
  Rectangle {
    anchors.centerIn: parent
    width: Math.round(620 * root.u)
    height: column.implicitHeight + Math.round(72 * root.u)
    radius: Style.cornerRadius
    color: Commons.Color.menu.background
    border.width: Math.max(1, Math.round(2 * root.u))
    border.color: Commons.Color.menu.border
    MouseArea { anchors.fill: parent }
    Column {
      id: column
      anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: Math.round(36 * root.u) }
      spacing: Math.round(34 * root.u)
      PlainText {
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: root.message
        font.pixelSize: Math.round(28 * root.u)
      }
      Row {
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: Math.round(24 * root.u)
        CouchButton { u: root.u; text: root.service ? root.service.t("confirm.cancel") : ""; isCurrent: root.current === 0; onActivated: root.choose(0) }
        CouchButton { u: root.u; text: root.service ? root.service.t("confirm.yes") : ""; isCurrent: root.current === 1; onActivated: root.choose(1) }
      }
    }
  }
}
