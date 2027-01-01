pragma Singleton
import QtQuick

// Where the bar widget finds the plugin's service. The shell hands the service
// to the overlay but not to a widget on the bar, so the overlay, which always
// loads beside the widget, leaves it here.
QtObject {
  property var service: null
}
