import QtQuick
import qs.Commons
import qs.Commons as Commons
import "../CouchModel.js" as CouchModel

// Pairing from the sofa. One row a device, with its buttons along it.
Item {
  id: root

  property var service
  property real u: 1
  property int row: 0
  property int column: 0
  property var devices: []
  property bool isScanning: false
  property string busyAddress: ""
  property string message: ""

  signal confirmRequested(string message, var action)

  readonly property var hints: !service ? [] : [
    { button: "accept", label: service.t("hint.select") },
    { button: "back", label: service.t("hint.back") }
  ]

  function open() {
    message = ""
    row = 0
    column = 0
    service.run(["omarchy-bluetooth", "list", "--json"], function(code, output) { root.take(code, output) })
  }

  function take(code, output) {
    if (code !== 0) { root.message = root.service.t("bt.failed"); return }
    root.devices = CouchModel.parseBluetoothDevices(output)
    var to = CouchModel.clampFocus(root.lengths, root.row, root.column)
    root.row = to.row
    root.column = to.column
  }

  // Only ever started by hand, and ends by itself.
  function scan() {
    if (root.isScanning) return
    root.isScanning = true
    root.message = ""
    root.service.run(["omarchy-bluetooth", "scan", "--timeout", "10", "--json"], function(code, output) {
      root.isScanning = false
      root.take(code, output)
    }, 40000)
  }

  function act(verb, device) {
    if (root.busyAddress) return
    root.busyAddress = device.address
    root.message = ""
    root.service.run(["omarchy-bluetooth", verb, device.address, "--json"], function(code) {
      root.busyAddress = ""
      if (code !== 0) root.message = root.service.t("bt.failed")
      root.service.run(["omarchy-bluetooth", "list", "--json"], function(code, output) { root.take(code, output) })
    }, 90000)
  }

  function buttonsFor(device) {
    var t = service.t
    var buttons = [device.isConnected
      ? { label: t("bt.disconnect"), run: function() { root.act("disconnect", device) } }
      : device.isPaired ? { label: t("bt.connect"), run: function() { root.act("connect", device) } }
      : { label: t("bt.pair"), run: function() { root.act("pair", device) } }]
    if (!device.isPaired) return buttons
    var role = service.roleOf(device.id)
    buttons.push({ label: t("role." + role), run: function() {
      root.service.setRole(device.id, device.name, CouchModel.ROLES[(CouchModel.ROLES.indexOf(role) + 1) % CouchModel.ROLES.length])
    } })
    buttons.push({ label: t("bt.forget"), run: function() {
      root.confirmRequested(t("confirm.forget").arg(device.name), function() { root.act("forget", device) })
    } })
    return buttons
  }

  function statusOf(device) {
    if (root.busyAddress === device.address) return service.t("bt.working")
    var status = service.t(device.isConnected ? "bt.connected" : device.isPaired ? "bt.paired" : "bt.new")
    return device.battery >= 0 ? service.t("bt.battery").arg(status).arg(I18n.formatNumber(device.battery)) : status
  }

  readonly property var rows: !service ? [] : [{ device: null, buttons: [{
    label: service.t(isScanning ? "bt.scanning" : "bt.scan"), run: root.scan }] }]
    .concat(devices.map(function(device) { return { device: device, buttons: root.buttonsFor(device) } }))
  readonly property var lengths: rows.map(function(entry) { return entry.buttons.length })

  function handle(action, isRepeat) {
    if (/^nav_/.test(action)) {
      var to = CouchModel.moveFocus(lengths, row, column, action.slice(4))
      row = to.row
      column = to.column
      return true
    }
    if (action !== "accept") return false
    var entry = rows[row]
    if (entry && entry.buttons[column]) entry.buttons[column].run()
    return true
  }

  PlainText {
    id: notice
    anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
    visible: text !== ""
    text: root.message || (root.service && root.devices.length === 0 && !root.isScanning ? root.service.t("bt.empty") : "")
    opacity: 0.8
    wrapMode: Text.WordWrap
    font.pixelSize: Math.round(22 * root.u)
  }

  ListView {
    id: list
    anchors { fill: parent; margins: Math.round(10 * root.u); bottomMargin: notice.height + Math.round(16 * root.u) }
    clip: true
    interactive: false
    // Keeps the ring around the first and last rows inside the clip.
    header: Item { width: 1; height: Math.round(10 * root.u) }
    footer: Item { width: 1; height: Math.round(10 * root.u) }
    spacing: Math.round(14 * root.u)
    model: root.rows.length
    currentIndex: root.row
    highlightMoveDuration: Style.duration(160)
    delegate: Item {
      id: entry
      required property int index
      readonly property var item: root.rows[index] || ({ device: null, buttons: [] })
      width: list.width
      height: Math.round(84 * root.u)

      Rectangle {
        visible: !!entry.item.device
        anchors.fill: parent
        radius: Style.cornerRadius
        color: Util.alpha(Commons.Color.menu.text, entry.index === root.row ? 0.12 : 0.05)
      }
      Column {
        visible: !!entry.item.device
        anchors { left: parent.left; right: buttons.left; verticalCenter: parent.verticalCenter; margins: Math.round(20 * root.u) }
        PlainText {
          width: parent.width
          text: entry.item.device ? entry.item.device.name : ""
          font.pixelSize: Math.round(24 * root.u)
        }
        PlainText {
          width: parent.width
          text: entry.item.device ? root.statusOf(entry.item.device) : ""
          opacity: 0.7
          font.pixelSize: Math.round(17 * root.u)
        }
      }
      Row {
        id: buttons
        anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: Math.round(16 * root.u) }
        spacing: Math.round(18 * root.u)
        Repeater {
          model: entry.item.buttons
          CouchButton {
            id: button
            required property var modelData
            required property int index
            u: root.u
            text: modelData.label
            isCurrent: entry.index === root.row && index === root.column
            onActivated: { root.row = entry.index; root.column = button.index; button.modelData.run() }
          }
        }
      }
    }
  }
}
