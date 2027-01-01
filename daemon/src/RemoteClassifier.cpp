#include "RemoteClassifier.hpp"

#include <linux/input-event-codes.h>
#include <linux/input.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>

namespace couch {
namespace {

// Some remotes expose a few letters as shortcuts; a keyboard has the alphabet.
constexpr int kKeyboardLetters = 15;

int letterCount(const NodeTraits& node) {
  static constexpr unsigned letters[] = {
      KEY_Q, KEY_W, KEY_E, KEY_R, KEY_T, KEY_Y, KEY_U, KEY_I, KEY_O, KEY_P, KEY_A, KEY_S, KEY_D,
      KEY_F, KEY_G, KEY_H, KEY_J, KEY_K, KEY_L, KEY_Z, KEY_X, KEY_C, KEY_V, KEY_B, KEY_N, KEY_M};
  return static_cast<int>(std::count_if(std::begin(letters), std::end(letters),
                                        [&node](unsigned code) { return node.hasKey(code); }));
}

bool hasAny(const std::vector<NodeTraits>& nodes, std::initializer_list<unsigned> codes) {
  return std::any_of(nodes.begin(), nodes.end(), [&codes](const NodeTraits& node) {
    return std::any_of(codes.begin(), codes.end(), [&node](unsigned code) { return node.hasKey(code); });
  });
}

bool isMac(std::string_view text) {
  if (text.size() != 17) return false;
  for (size_t i = 0; i < text.size(); ++i) {
    const auto c = static_cast<unsigned char>(text[i]);
    if (i % 3 == 2 ? c != ':' : !std::isxdigit(c)) return false;
  }
  return true;
}

}  // namespace

bool NodeTraits::hasKey(unsigned code) const {
  const size_t word = code / 64;
  return word < keyBits.size() && (keyBits[word] >> (code % 64) & 1);
}

std::vector<uint64_t> parseCapabilities(std::string_view text) {
  std::vector<uint64_t> words;
  size_t at = 0;
  while (at < text.size()) {
    if (std::isspace(static_cast<unsigned char>(text[at]))) {
      ++at;
      continue;
    }
    uint64_t word = 0;
    const auto [end, error] = std::from_chars(text.data() + at, text.data() + text.size(), word, 16);
    if (error != std::errc{}) return {};
    words.push_back(word);
    at = static_cast<size_t>(end - text.data());
  }
  std::reverse(words.begin(), words.end());
  return words;
}

std::string deviceIdFor(uint16_t bus, uint16_t vendor, uint16_t product, std::string_view uniq) {
  if (isMac(uniq)) {
    std::string id = "bt:";
    for (char c : uniq) id += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return id;
  }
  // The bus keeps unrelated devices with made-up numbers apart: a built-in
  // keyboard is 0001:0001, and so is many a cheap remote.
  char id[24];
  if (bus == BUS_USB) std::snprintf(id, sizeof id, "usb:%04x:%04x", vendor, product);
  else std::snprintf(id, sizeof id, "hid:%04x:%04x:%04x", bus, vendor, product);
  return id;
}

Verdict classify(const std::vector<NodeTraits>& nodes, Role role) {
  if (nodes.empty()) return {false, "no_nodes"};
  for (const NodeTraits& node : nodes)
    if (node.name == kVirtualDeviceName) return {false, "own_virtual_device"};

  // No setting may grab a built-in keyboard: with it gone there is no way back.
  const uint16_t bus = nodes.front().bus;
  if (bus != BUS_BLUETOOTH && bus != BUS_USB) return {false, "built_in_device"};
  if (role == Role::Ignore) return {false, "role_ignore"};
  if (role == Role::Gamepad) return {false, "role_gamepad"};
  for (const NodeTraits& node : nodes)
    if (node.isJoystick) return {false, "gamepad"};
  if (role == Role::Remote) return {true, "role_remote"};

  if (bus != BUS_BLUETOOTH) return {false, "not_bluetooth"};
  for (const NodeTraits& node : nodes)
    if (letterCount(node) >= kKeyboardLetters) return {false, "full_keyboard"};

  const bool hasDirections = hasAny(nodes, {KEY_UP}) && hasAny(nodes, {KEY_DOWN}) &&
                             hasAny(nodes, {KEY_LEFT}) && hasAny(nodes, {KEY_RIGHT});
  const bool hasHomeOrBack = hasAny(nodes, {KEY_HOMEPAGE, KEY_HOME, KEY_BACK, KEY_EXIT});
  const bool hasAccept = hasAny(nodes, {KEY_ENTER, KEY_SELECT, KEY_OK, KEY_KPENTER});
  const bool hasMedia = hasAny(nodes, {KEY_PLAYPAUSE, KEY_VOLUMEUP, KEY_MENU});
  // Headphones also send play and volume over Bluetooth, so media keys alone
  // aren't enough: their buttons would stop working for as long as we grabbed.
  if (hasDirections && (hasHomeOrBack || hasAccept)) return {true, "navigation_keys"};
  if (hasHomeOrBack && hasMedia) return {true, "consumer_control"};
  return {false, "no_navigation_keys"};
}

std::optional<Control> remoteControlFor(unsigned keyCode) {
  switch (keyCode) {
    case KEY_UP: return Control::Up;
    case KEY_DOWN: return Control::Down;
    case KEY_LEFT: return Control::Left;
    case KEY_RIGHT: return Control::Right;
    case KEY_ENTER:
    case KEY_KPENTER:
    case KEY_SELECT:
    case KEY_OK: return Control::A;
    case KEY_BACK:
    case KEY_EXIT:
    case KEY_ESC: return Control::B;
    case KEY_HOME:
    case KEY_HOMEPAGE: return Control::Guide;
    case KEY_MENU:
    case KEY_COMPOSE:
    case KEY_CONTEXT_MENU: return Control::Menu;
    case KEY_VOLUMEUP: return Control::VolumeUp;
    case KEY_VOLUMEDOWN: return Control::VolumeDown;
    case KEY_MUTE: return Control::Mute;
    case KEY_PLAY:
    case KEY_PAUSE:
    case KEY_PLAYPAUSE: return Control::PlayPause;
    case KEY_NEXTSONG:
    case KEY_FASTFORWARD: return Control::NextTrack;
    case KEY_PREVIOUSSONG:
    case KEY_REWIND: return Control::PreviousTrack;
    default: return std::nullopt;
  }
}

}  // namespace couch
