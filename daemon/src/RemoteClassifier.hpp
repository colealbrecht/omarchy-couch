#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Types.hpp"

namespace couch {

inline constexpr const char* kVirtualDeviceName = "omarchy-couch-virtual";

// One /dev/input/event node, described from sysfs, which anyone may read. A
// device is judged before it is opened, so a rejected keyboard never is.
struct NodeTraits {
  std::string path;
  std::string id;    // shared by every node of one physical device
  std::string name;
  uint16_t bus = 0;
  bool isJoystick = false;
  std::vector<uint64_t> keyBits;  // lowest word first

  bool hasKey(unsigned code) const;
};

struct Verdict {
  bool isRemote = false;
  std::string_view reason;
};

// Parses a sysfs capabilities line: hex words, highest first.
std::vector<uint64_t> parseCapabilities(std::string_view text);

// "bt:<mac>" for Bluetooth, "usb:<vendor>:<product>" for USB, else
// "hid:<bus>:<vendor>:<product>".
std::string deviceIdFor(uint16_t bus, uint16_t vendor, uint16_t product, std::string_view uniq);

// Judges every node of one device together. A Bluetooth desk keyboard has a
// "Consumer Control" node that looks exactly like a remote on its own, so one
// node with letters on it clears the whole device.
Verdict classify(const std::vector<NodeTraits>& nodes, Role role);

// What a remote's key means, if anything.
std::optional<Control> remoteControlFor(unsigned keyCode);

}  // namespace couch
