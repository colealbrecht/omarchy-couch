#pragma once

#include <linux/input-event-codes.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Types.hpp"

namespace couch {

inline constexpr size_t kMaxLineBytes = 8192;
inline constexpr size_t kMaxTextBytes = 256;
inline constexpr size_t kMaxIdBytes = 64;

struct Command {
  enum class Type { GetState, SetMode, ReloadConfig, Rumble, EmitKey, EmitText, ClassifyDevice, Ping };
  Type type = Type::Ping;
  Mode mode = Mode::Desktop;
  std::string deviceId;
  double weak = 0, strong = 0;
  int durationMs = 0;
  unsigned keyCode = 0;
  std::string text;
  Role role = Role::Auto;
};

struct CommandResult {
  std::optional<Command> command;
  std::string error;  // A stable code, never an echo of what was sent.
};

CommandResult parseCommand(std::string_view line);

// A key on a US layout, which is what the virtual keyboard types on.
struct KeyStroke {
  unsigned code = 0;
  bool isShifted = false;
};
std::optional<KeyStroke> strokeFor(char c);

struct DeviceInfo {
  std::string id;
  DeviceKind kind = DeviceKind::Gamepad;
  std::string name;
  std::string family;
  std::optional<int> battery;
};

struct ErrorInfo {
  std::string code;
  std::string message;
  bool operator==(const ErrorInfo&) const = default;
};

std::string deviceAddedEvent(const DeviceInfo& device);
std::string deviceRemovedEvent(const std::string& id);
std::string inputEvent(const std::string& deviceId, const std::string& action, bool isRepeat);
std::string modeChangedEvent(Mode mode, const std::string& reason);
std::string stateEvent(Mode mode, const std::vector<DeviceInfo>& devices, bool isGrabActive,
                       const std::vector<ErrorInfo>& errors);
std::string errorEvent(const ErrorInfo& error);
std::string pongEvent();

}  // namespace couch
