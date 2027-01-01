import QtQuick
import Quickshell
import Quickshell.Wayland
import qs.Commons
import qs.Commons as Commons
import qs.Ui
import "components"
import "state"

// The fullscreen couch interface, and two small windows that stand over the
// desktop on their own: the on-screen keyboard and the prompt.
Item {
  id: root

  property var shell: null
  property var manifest: null
  property var service: null
  property bool opened: false
  property string view: "home"

  onServiceChanged: CouchState.service = service

  function open(payloadJson) {
    var wanted = ""
    try { wanted = String(JSON.parse(payloadJson || "{}").view || "") } catch (e) {}
    confirm.cancel()
    if (service) service.isTyping = false
    homeView.reset()
    opened = true
    show(["home", "settings", "theme", "bluetooth"].indexOf(wanted) >= 0 ? wanted : "home")
    Qt.callLater(function() { keyCatcher.forceActiveFocus() })
  }

  function close() {
    opened = false
    confirm.cancel()
    if (service) service.isTyping = false
  }

  function dismiss() {
    if (shell) shell.hide("calbrecht.couch")
    else close()
  }

  function show(next) {
    view = next === "theme" ? "settings" : next
    if (view === "settings") settingsView.open(next)
    else if (view === "bluetooth") bluetoothView.open()
  }

  readonly property var currentView: view === "settings" ? settingsView : view === "bluetooth" ? bluetoothView : homeView

  Binding {
    target: root.service
    when: !!root.service
    property: "isHomeOpen"
    value: root.opened
  }

  function handle(action, isRepeat) {
    // Nothing that acts should act again because a button was held.
    if (isRepeat && !/^nav_|^backspace$/.test(action)) return
    if (confirm.isOpen) { confirm.handle(mirrored(action), isRepeat); return }
    if (service.isTyping) { searchKeyboard.handle(action, isRepeat); return }
    if (currentView.handle(mirrored(action), isRepeat)) return
    switch (action) {
    case "back": view === "home" ? dismiss() : show("home"); break
    case "quick_settings": show(view === "settings" ? "home" : "settings"); break
    case "search":
      show("home")
      searchKeyboard.reset()
      service.isTyping = true
      break
    }
  }

  // The layout runs the other way in a right-to-left language; buttons don't.
  function mirrored(action) {
    if (!Commons.I18n.rightToLeft) return action
    return action === "nav_left" ? "nav_right" : action === "nav_right" ? "nav_left" : action
  }

  Connections {
    target: root.service
    function onInputAction(action, isRepeat) {
      if (root.service.isOskOpen) desktopKeyboard.handle(action, isRepeat)
      else if (root.opened) root.handle(action, isRepeat)
    }
  }

  OverlayWindow {
    id: panel
    shown: root.opened || stage.opacity > 0
    WlrLayershell.namespace: "omarchy-couch-home"
    readonly property real u: Math.max(0.5, Math.min(width / 1920, height / 1080))

    Rectangle {
      anchors.fill: parent
      color: Util.alpha(Commons.Color.background, 0.94)
      opacity: stage.opacity
    }

    Item {
      id: stage
      anchors.fill: parent
      opacity: root.opened ? 1 : 0
      scale: root.opened ? 1 : 0.97
      Behavior on opacity { NumberAnimation { duration: Style.duration(root.opened ? 180 : 120); easing.type: Easing.OutCubic } }
      Behavior on scale {
        NumberAnimation { duration: Style.duration(root.opened ? 180 : 120); easing.type: Easing.Bezier; easing.bezierCurve: Style.easeOut }
      }

      Item {
        id: keyCatcher
        anchors.fill: parent
        focus: true
        Keys.onPressed: function(event) {
          if (!root.service) return
          // Physical keys write the search themselves, on-screen keys up or not.
          if (root.view === "home" && !confirm.isOpen) {
            if (Util.editsFilter(event, homeView.query)) {
              homeView.query = Util.editedFilter(event, homeView.query)
              event.accepted = true
              return
            }
            var isPrintable = event.text.length === 1 && event.text.charCodeAt(0) >= 32 && event.text.charCodeAt(0) !== 127
            if (isPrintable && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
              if (event.text !== "/" && (event.text !== " " || homeView.query)) homeView.query += event.text
              else if (event.text === "/") root.handle("search", false)
              event.accepted = true
              return
            }
          }
          var actions = {}
          actions[Qt.Key_Up] = "nav_up"
          actions[Qt.Key_Down] = "nav_down"
          actions[Qt.Key_Left] = "nav_left"
          actions[Qt.Key_Right] = "nav_right"
          actions[Qt.Key_Return] = actions[Qt.Key_Enter] = "accept"
          actions[Qt.Key_Escape] = "back"
          actions[Qt.Key_Tab] = "tab_next"
          actions[Qt.Key_Backtab] = "tab_prev"
          actions[Qt.Key_F2] = "quick_settings"
          actions[Qt.Key_F3] = actions[Qt.Key_Menu] = "context"
          var action = actions[event.key]
          if (!action) return
          root.service.activeFamily = ""
          root.handle(action, event.isAutoRepeat)
          event.accepted = true
        }
      }

      Item {
        id: header
        anchors { left: parent.left; right: parent.right; top: parent.top }
        anchors.margins: Math.round(56 * panel.u)
        height: Math.round(52 * panel.u)
        PlainText {
          anchors { left: parent.left; verticalCenter: parent.verticalCenter }
          text: !root.service ? "" : root.service.t(root.view === "settings" ? "settings.title" : root.view === "bluetooth" ? "bt.title" : "home.title")
          font.pixelSize: Math.round(38 * panel.u)
          font.bold: true
        }
        PlainText {
          anchors { right: parent.right; verticalCenter: parent.verticalCenter }
          text: clock.date.toLocaleTimeString(Qt.locale(Commons.I18n.formatLocale), Locale.ShortFormat)
          opacity: 0.8
          font.pixelSize: Math.round(30 * panel.u)
        }
        SystemClock { id: clock; precision: SystemClock.Minutes; enabled: root.opened }
      }

      // Something the person on the sofa needs to know to get going.
      PlainText {
        id: problem
        anchors { left: header.left; right: header.right; top: header.bottom }
        visible: text !== ""
        color: Commons.Color.urgent
        font.pixelSize: Math.round(19 * panel.u)
        text: {
          if (!root.service) return ""
          if (!root.service.isConnected) return root.service.t("error.noDaemon")
          if (root.service.daemonErrors.indexOf("uinput_unavailable") >= 0) return root.service.t("error.uinput")
          if (root.service.daemonErrors.indexOf("evdev_permission_denied") >= 0) return root.service.t("error.remoteDenied")
          return ""
        }
      }

      Item {
        id: body
        anchors {
          left: parent.left; right: parent.right; top: problem.visible ? problem.bottom : header.bottom; bottom: footer.top
          leftMargin: Math.round(42 * panel.u); rightMargin: Math.round(42 * panel.u)
          topMargin: Math.round(24 * panel.u); bottomMargin: Math.round(16 * panel.u)
        }
        HomeView {
          id: homeView
          visible: root.view === "home"
          anchors { left: parent.left; right: parent.right; top: parent.top; bottom: searchKeyboard.visible ? searchKeyboard.top : parent.bottom }
          service: root.service
          u: panel.u
          onViewRequested: function(view) { root.show(view) }
          onConfirmRequested: function(message, action) { confirm.ask(message, action) }
        }
        QuickSettingsView {
          id: settingsView
          visible: root.view === "settings"
          anchors { top: parent.top; bottom: parent.bottom; horizontalCenter: parent.horizontalCenter }
          width: Math.min(parent.width, Math.round(1200 * panel.u))
          service: root.service
          u: panel.u
        }
        BluetoothPairView {
          id: bluetoothView
          visible: root.view === "bluetooth"
          anchors { top: parent.top; bottom: parent.bottom; horizontalCenter: parent.horizontalCenter }
          width: Math.min(parent.width, Math.round(1300 * panel.u))
          service: root.service
          u: panel.u
          onConfirmRequested: function(message, action) { confirm.ask(message, action) }
        }
        VirtualKeyboard {
          id: searchKeyboard
          visible: !!root.service && root.service.isTyping && root.view === "home"
          anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter }
          width: implicitWidth
          height: implicitHeight
          service: root.service
          u: panel.u
          canCompose: false
          onTyped: function(text) { homeView.query += text }
          onKeyPressed: function(name) {
            if (name === "Backspace") homeView.query = homeView.query.slice(0, -1)
            else if (name === "Enter") root.service.isTyping = false
          }
          onClosed: root.service.isTyping = false
        }
      }

      InputHintBar {
        id: footer
        anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: Math.round(36 * panel.u) }
        height: Math.round(34 * panel.u)
        u: panel.u
        family: root.service ? root.service.activeFamily : ""
        hints: !root.service ? [] : root.service.isTyping ? keyboardHints.list : root.currentView.hints
      }

      Rectangle {
        id: message
        readonly property string wanted: root.service ? root.service.homeMessage : ""
        // Kept while it fades out.
        property string shownText: ""
        onWantedChanged: if (wanted) shownText = wanted
        anchors { bottom: footer.top; horizontalCenter: parent.horizontalCenter; bottomMargin: Math.round(28 * panel.u) }
        width: Math.min(parent.width * 0.8, messageText.implicitWidth + Math.round(64 * panel.u))
        height: messageText.implicitHeight + Math.round(36 * panel.u)
        radius: Style.cornerRadius
        color: Commons.Color.menu.background
        border.width: Math.max(1, Math.round(2 * panel.u))
        border.color: Commons.Color.accent
        opacity: wanted ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Style.duration(message.wanted ? 180 : 120); easing.type: Easing.OutCubic } }
        PlainText {
          id: messageText
          anchors.centerIn: parent
          width: Math.min(implicitWidth, panel.width * 0.8 - Math.round(64 * panel.u))
          horizontalAlignment: Text.AlignHCenter
          text: message.shownText
          font.pixelSize: Math.round(24 * panel.u)
        }
      }

      ConfirmSheet {
        id: confirm
        anchors.fill: parent
        service: root.service
        u: panel.u
      }
    }
  }

  QtObject {
    id: keyboardHints
    readonly property var list: !root.service ? [] : [
      { button: "accept", label: root.service.t("hint.type") },
      { button: "backspace", label: root.service.t("hint.backspace") },
      { button: "space", label: root.service.t("hint.space") },
      { button: "shift", label: root.service.t("hint.shift") },
      { button: "symbols", label: root.service.t("hint.symbols") },
      { button: "submit", label: root.service.t("hint.enter") },
      { button: "back", label: root.service.t("hint.close") }
    ]
  }

  // Never takes the keyboard focus: what it types must land in the window
  // that has it.
  PanelWindow {
    id: keyboardWindow
    readonly property bool isOpen: !!root.service && root.service.isOskOpen
    readonly property real u: screen ? Math.max(0.5, Math.min(screen.width / 1920, screen.height / 1080)) : 1
    onIsOpenChanged: if (isOpen) desktopKeyboard.reset()
    visible: isOpen || sheet.opacity > 0
    color: "transparent"
    exclusionMode: ExclusionMode.Ignore
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
    WlrLayershell.namespace: "omarchy-couch-osk"
    anchors.bottom: true
    margins.bottom: Math.round(36 * u)
    implicitWidth: Math.round(980 * u)
    implicitHeight: sheetColumn.implicitHeight + Math.round(48 * u)

    Rectangle {
      id: sheet
      anchors.fill: parent
      radius: Style.cornerRadius
      color: Util.alpha(Commons.Color.menu.background, 0.96)
      border.width: Math.max(1, Math.round(2 * keyboardWindow.u))
      border.color: Commons.Color.menu.border
      opacity: keyboardWindow.isOpen ? 1 : 0
      Behavior on opacity { NumberAnimation { duration: Style.duration(keyboardWindow.isOpen ? 180 : 120); easing.type: Easing.OutCubic } }

      Column {
        id: sheetColumn
        anchors.centerIn: parent
        spacing: Math.round(18 * keyboardWindow.u)
        VirtualKeyboard {
          id: desktopKeyboard
          width: implicitWidth
          height: implicitHeight
          service: root.service
          u: keyboardWindow.u
          onTyped: function(text) { root.service.typeText(text) }
          onKeyPressed: function(name) { root.service.pressKey(name) }
          onClosed: root.service.isOskOpen = false
        }
        InputHintBar {
          anchors.horizontalCenter: parent.horizontalCenter
          u: keyboardWindow.u * 0.8
          family: root.service && root.service.activeFamily ? root.service.activeFamily : "xbox"
          hints: keyboardHints.list
        }
      }
    }
  }

  PromptToast { service: root.service }
}
