import QtQuick
import qs.Commons
import qs.Commons as Commons

// The only text element the plugin uses. Device names, track titles and app
// names come from outside, and Text would otherwise render markup in them.
Text {
  textFormat: Text.PlainText
  color: Commons.Color.menu.text
  font.family: Style.font.family
  elide: Text.ElideRight
}
