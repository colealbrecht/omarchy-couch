#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace couch {

enum class Mode { Desktop, CouchUi, Osk, Pointer, Passthrough };

constexpr std::string_view modeName(Mode mode) {
  switch (mode) {
    case Mode::Desktop: return "desktop";
    case Mode::CouchUi: return "couch_ui";
    case Mode::Osk: return "osk";
    case Mode::Pointer: return "pointer";
    case Mode::Passthrough: return "passthrough";
  }
  return "desktop";
}

inline std::optional<Mode> modeFromName(std::string_view name) {
  for (Mode mode : {Mode::Desktop, Mode::CouchUi, Mode::Osk, Mode::Pointer, Mode::Passthrough})
    if (modeName(mode) == name) return mode;
  return std::nullopt;
}

enum class DeviceKind { Gamepad, Remote };

// What the user said a device is. Auto leaves it to the classifier.
enum class Role { Auto, Ignore, Gamepad, Remote };

inline std::optional<Role> roleFromName(std::string_view name) {
  if (name == "auto") return Role::Auto;
  if (name == "ignore") return Role::Ignore;
  if (name == "gamepad") return Role::Gamepad;
  if (name == "remote") return Role::Remote;
  return std::nullopt;
}

// Buttons of a pad, and the remote keys that mean the same thing: OK is A,
// Back is B, Home is Guide. Menu and the media keys exist only on remotes.
enum class Control {
  A, B, X, Y,
  Up, Down, Left, Right,
  LeftShoulder, RightShoulder, LeftTrigger, RightTrigger,
  Back, Start, Guide, LeftStick, RightStick,
  Menu, VolumeUp, VolumeDown, Mute, PlayPause, NextTrack, PreviousTrack
};

}  // namespace couch
