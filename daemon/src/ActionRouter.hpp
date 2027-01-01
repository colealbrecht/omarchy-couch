#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "PointerController.hpp"
#include "Types.hpp"

namespace couch {

struct RouterConfig {
  int64_t guideHoldMs = 600;
  int64_t passthroughHoldMs = 1500;
  int64_t navRepeatDelayMs = 400;
  int64_t navRepeatIntervalMs = 110;
};

enum class EmitKey {
  Up, Down, Left, Right, VolumeUp, VolumeDown, Mute, PlayPause, NextTrack, PreviousTrack
};
enum class MouseButton { Left, Right, Middle };

// What the daemon should do about an input: tell the plugin (Input), change
// mode, or press something on the virtual device.
struct Action {
  enum class Type { Input, ModeChange, KeyTap, Mouse };
  Type type = Type::Input;
  std::string deviceId;
  std::string name;  // Input: the action; ModeChange: the reason
  bool isRepeat = false;
  Mode mode = Mode::Desktop;
  EmitKey key = EmitKey::Up;
  MouseButton button = MouseButton::Left;
  bool isDown = false;
};

// The mode state machine. Pure: time comes in as an argument, and everything
// it wants done comes back as actions, so tests need no device and no clock.
class ActionRouter {
 public:
  using Actions = std::vector<Action>;

  explicit ActionRouter(RouterConfig config = {}) : config_(config) {}

  Mode mode() const { return mode_; }
  void setConfig(RouterConfig config) { config_ = config; }

  Actions setMode(Mode mode, const std::string& reason);
  Actions onControl(const std::string& deviceId, DeviceKind kind, Control control, bool isDown, int64_t nowMs);
  // A remote key the kernel is repeating. Only volume repeats this way;
  // directions repeat on the router's own timer.
  Actions onKernelRepeat(const std::string& deviceId, Control control);
  Actions onLeftStick(const std::string& deviceId, double x, double y, int64_t nowMs);
  Actions onTimer(int64_t nowMs);
  Actions removeDevice(const std::string& deviceId);
  std::optional<int64_t> nextDeadline() const;

  // The pointer-relevant buttons currently held: D-pad of remotes, triggers.
  void fillPointerInput(PointerInput& input) const;

 private:
  struct Device {
    DeviceKind kind = DeviceKind::Gamepad;
    std::set<Control> held;
    std::optional<int64_t> guideSince;
    // The hold or a chord already acted, so letting go means nothing.
    bool isGuideSpent = false;
    std::optional<Control> stickDirection;
  };
  struct Repeat {
    std::string deviceId;
    Control control;
    int64_t dueMs;
  };

  Actions onGuide(const std::string& id, Device& device, bool isDown, int64_t nowMs);
  Actions onPress(const std::string& id, Device& device, Control control, int64_t nowMs);
  Actions navigate(const std::string& id, Control control, int64_t nowMs);
  Actions releaseMouse();
  int64_t holdMs() const;
  bool isNavigating() const { return mode_ == Mode::CouchUi || mode_ == Mode::Osk; }

  RouterConfig config_;
  Mode mode_ = Mode::Desktop;
  std::map<std::string, Device> devices_;
  std::optional<Repeat> repeat_;
  std::map<MouseButton, std::string> mouseHeldBy_;
};

}  // namespace couch
