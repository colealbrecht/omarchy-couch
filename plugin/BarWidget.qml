import QtQuick
import qs.Commons
import qs.Commons as Commons
import qs.Ui
import "components"
import "state"

// A gamepad on the bar: dim with nothing connected, lit in Couch Mode. Left
// click opens Couch Home, right click the shortcuts.
BarWidget {
  id: root
  moduleName: "calbrecht.couch"
  implicitWidth: button.implicitWidth
  implicitHeight: button.implicitHeight

  readonly property var service: CouchState.service
  property bool couchActive: service ? service.isCouchActive : false
  property int deviceCount: service ? service.deviceCount : 0
  property bool isConnected: service ? service.isConnected : false
  property bool popupOpen: false
  function close() { popupOpen = false }

  Commons.Translations { id: strings; directory: Qt.resolvedUrl("i18n") }

  WidgetButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    text: root.deviceCount > 0 || root.couchActive ? "󰊗" : "󰺷"
    active: root.couchActive
    dimmed: root.deviceCount === 0 && !root.couchActive
    tooltipText: root.couchActive ? strings.t("bar.tooltipActive")
      : !root.isConnected ? strings.t("bar.noDaemon")
      : root.deviceCount > 0 ? strings.tn("bar.devices", root.deviceCount).arg(Commons.I18n.formatNumber(root.deviceCount))
      : strings.t("bar.tooltip")
    onPressed: function(mouseButton) {
      if (mouseButton === Qt.RightButton) {
        root.popupOpen = !root.popupOpen
      } else if (root.service) {
        root.popupOpen = false
        root.service.isHomeOpen ? root.service.closeHome() : root.service.openHome("home")
      }
    }
  }

  Rectangle {
    visible: root.deviceCount > 0
    anchors { right: parent.right; bottom: parent.bottom; rightMargin: Style.space(4); bottomMargin: Style.space(5) }
    width: Style.space(5)
    height: width
    radius: width / 2
    color: Commons.Color.accent
  }

  PopupCard {
    id: popup
    anchorItem: root
    bar: root.bar
    owner: root
    open: root.popupOpen
    contentWidth: popup.fittedContentWidth(Style.space(240))
    contentHeight: popup.fittedContentHeight(menu.implicitHeight)

    Column {
      id: menu
      width: parent.width
      PopupMenuRow {
        text: strings.t("menu.home")
        onTriggered: { root.close(); if (root.service) root.service.openHome("home") }
      }
      PopupMenuRow {
        text: strings.t("menu.pointer")
        checked: !!root.service && root.service.isPointerOn
        onTriggered: { root.close(); if (root.service) root.service.togglePointer() }
      }
      PopupMenuRow {
        text: strings.t("menu.osk")
        checked: !!root.service && root.service.isOskOpen
        onTriggered: { root.close(); if (root.service) root.service.isOskOpen = !root.service.isOskOpen }
      }
      PopupMenuRow {
        text: strings.t(root.couchActive ? "menu.exit" : "menu.enter")
        onTriggered: {
          root.close()
          if (root.service) root.couchActive ? root.service.exitCouchMode() : root.service.enterCouchMode()
        }
      }
    }
  }
}
