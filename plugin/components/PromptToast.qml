import QtQuick
import Quickshell
import Quickshell.Wayland
import qs.Commons
import qs.Commons as Commons

// A card in the corner: a controller connected, or a desktop to put back.
// Takes no focus, so it never interrupts typing.
PanelWindow {
  id: root

  property var service
  readonly property string kind: service ? service.promptKind : ""
  // What was last shown, to have something to fade out.
  property string shownKind: ""
  onKindChanged: if (kind) { shownKind = kind; expiry.restart() }
  readonly property bool isRecovery: shownKind === "recover"

  visible: kind !== "" || card.opacity > 0
  color: "transparent"
  exclusionMode: ExclusionMode.Ignore
  WlrLayershell.layer: WlrLayer.Overlay
  WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
  WlrLayershell.namespace: "omarchy-couch-prompt"
  anchors { bottom: true; right: true }
  margins { bottom: Style.space(24); right: Style.space(24) }
  implicitWidth: Style.space(360)
  implicitHeight: content.implicitHeight + Style.space(36)

  Timer {
    id: expiry
    // The desktop is still in Couch Mode's clothes, so that one waits longer.
    interval: root.isRecovery ? 60000 : 10000
    running: root.kind !== ""
    onTriggered: root.service.promptKind = ""
  }

  Rectangle {
    id: card
    anchors.fill: parent
    radius: Style.cornerRadius
    color: Commons.Color.notifications.background
    border.width: Math.max(1, Style.space(2))
    border.color: Commons.Color.notifications.border
    opacity: root.kind ? 1 : 0
    scale: root.kind ? 1 : 0.97
    Behavior on opacity { NumberAnimation { duration: Style.duration(root.kind ? 180 : 120); easing.type: Easing.OutCubic } }
    Behavior on scale { NumberAnimation { duration: Style.duration(180); easing.type: Easing.OutCubic } }

    Column {
      id: content
      anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: Style.space(18) }
      spacing: Style.space(10)
      PlainText {
        width: parent.width
        text: !root.service ? "" : root.isRecovery ? root.service.t("prompt.recoverTitle")
          : root.service.t("prompt.deviceTitle").arg(root.service.promptDevice)
        color: Commons.Color.notifications.text
        font.pixelSize: Style.font.heading
        font.bold: true
      }
      PlainText {
        width: parent.width
        wrapMode: Text.WordWrap
        text: root.service ? root.service.t(root.isRecovery ? "prompt.recoverBody" : "prompt.deviceBody") : ""
        color: Commons.Color.notifications.text
        font.pixelSize: Style.font.title
      }
      Row {
        spacing: Style.space(10)
        CouchButton {
          u: Style.space(10) / 14
          isCurrent: true
          text: root.service ? root.service.t(root.isRecovery ? "prompt.restore" : "prompt.open") : ""
          onActivated: root.isRecovery ? root.service.restoreDesktop() : root.service.openHome("home")
        }
        CouchButton {
          u: Style.space(10) / 14
          text: root.service ? root.service.t(root.isRecovery ? "prompt.keep" : "prompt.dismiss") : ""
          onActivated: root.isRecovery ? root.service.dismissRecovery() : root.service.promptKind = ""
        }
      }
    }
  }
}
