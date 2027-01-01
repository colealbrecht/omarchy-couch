#include "ActionRouter.hpp"

#include <algorithm>
#include <cmath>

namespace couch {
namespace {

// Apart, so a stick resting near the threshold doesn't chatter.
constexpr double kStickPress = 0.55;
constexpr double kStickRelease = 0.40;

Action input(const std::string& id, std::string name, bool isRepeat = false) {
  Action action;
  action.type = Action::Type::Input;
  action.deviceId = id;
  action.name = std::move(name);
  action.isRepeat = isRepeat;
  return action;
}

Action tap(const std::string& id, EmitKey key) {
  Action action;
  action.type = Action::Type::KeyTap;
  action.deviceId = id;
  action.key = key;
  return action;
}

Action mouse(const std::string& id, MouseButton button, bool isDown) {
  Action action;
  action.type = Action::Type::Mouse;
  action.deviceId = id;
  action.button = button;
  action.isDown = isDown;
  return action;
}

const char* navName(Control control) {
  switch (control) {
    case Control::Up: return "nav_up";
    case Control::Down: return "nav_down";
    case Control::Left: return "nav_left";
    case Control::Right: return "nav_right";
    default: return nullptr;
  }
}

std::optional<EmitKey> mediaKey(Control control) {
  switch (control) {
    case Control::VolumeUp: return EmitKey::VolumeUp;
    case Control::VolumeDown: return EmitKey::VolumeDown;
    case Control::Mute: return EmitKey::Mute;
    case Control::PlayPause: return EmitKey::PlayPause;
    case Control::NextTrack: return EmitKey::NextTrack;
    case Control::PreviousTrack: return EmitKey::PreviousTrack;
    default: return std::nullopt;
  }
}

const char* couchName(Control control) {
  switch (control) {
    case Control::A: return "accept";
    case Control::B: return "back";
    case Control::X: return "context";
    case Control::Y: return "search";
    case Control::LeftShoulder: return "tab_prev";
    case Control::RightShoulder: return "tab_next";
    case Control::Start:
    case Control::Menu: return "quick_settings";
    default: return nullptr;
  }
}

const char* oskName(Control control) {
  switch (control) {
    case Control::A: return "accept";
    case Control::B: return "back";
    case Control::X: return "backspace";
    case Control::Y: return "space";
    case Control::LeftShoulder: return "shift";
    case Control::RightShoulder:
    case Control::Menu: return "symbols";
    case Control::Start: return "submit";
    default: return nullptr;
  }
}

std::optional<MouseButton> mouseButton(Control control) {
  switch (control) {
    case Control::A: return MouseButton::Left;
    case Control::B: return MouseButton::Right;
    case Control::X: return MouseButton::Middle;
    default: return std::nullopt;
  }
}

void append(ActionRouter::Actions& into, ActionRouter::Actions&& from) {
  into.insert(into.end(), from.begin(), from.end());
}

}  // namespace

int64_t ActionRouter::holdMs() const {
  return mode_ == Mode::Passthrough ? config_.passthroughHoldMs : config_.guideHoldMs;
}

ActionRouter::Actions ActionRouter::releaseMouse() {
  Actions out;
  for (const auto& [button, id] : mouseHeldBy_) out.push_back(mouse(id, button, false));
  mouseHeldBy_.clear();
  return out;
}

ActionRouter::Actions ActionRouter::setMode(Mode mode, const std::string& reason) {
  if (mode == mode_) return {};
  Actions out = releaseMouse();
  mode_ = mode;
  repeat_.reset();
  // A direction held across the change must be let go before it counts again.
  Action change;
  change.type = Action::Type::ModeChange;
  change.mode = mode;
  change.name = reason;
  out.push_back(change);
  return out;
}

ActionRouter::Actions ActionRouter::onControl(const std::string& deviceId, DeviceKind kind, Control control,
                                              bool isDown, int64_t nowMs) {
  Device& device = devices_[deviceId];
  device.kind = kind;
  const bool wasDown = device.held.count(control) > 0;
  if (wasDown == isDown) return {};
  if (isDown) device.held.insert(control);
  else device.held.erase(control);

  if (control == Control::Guide) return onGuide(deviceId, device, isDown, nowMs);
  if (isDown) return onPress(deviceId, device, control, nowMs);

  if (repeat_ && repeat_->deviceId == deviceId && repeat_->control == control) repeat_.reset();
  if (const auto button = mouseButton(control)) {
    const auto held = mouseHeldBy_.find(*button);
    if (held != mouseHeldBy_.end() && held->second == deviceId) {
      mouseHeldBy_.erase(held);
      return {mouse(deviceId, *button, false)};
    }
  }
  return {};
}

ActionRouter::Actions ActionRouter::onGuide(const std::string& id, Device& device, bool isDown, int64_t nowMs) {
  if (isDown) {
    device.guideSince = nowMs;
    device.isGuideSpent = false;
    if (mode_ == Mode::Passthrough && device.held.count(Control::Back) && device.held.count(Control::Start)) {
      device.isGuideSpent = true;
      return {input(id, "summon")};
    }
    return {};
  }

  const bool wasTap = device.guideSince && !device.isGuideSpent;
  device.guideSince.reset();
  device.isGuideSpent = false;
  if (!wasTap) return {};
  switch (mode_) {
    case Mode::Passthrough: return {};  // The game's own Guide press.
    case Mode::Pointer: return setMode(Mode::Desktop, "guide_tap");
    default: return {input(id, "home")};
  }
}

ActionRouter::Actions ActionRouter::onPress(const std::string& id, Device& device, Control control, int64_t nowMs) {
  if (mode_ == Mode::Passthrough) {
    const bool isCombo = device.held.count(Control::Back) && device.held.count(Control::Start) &&
                         device.held.count(Control::Guide);
    if (!isCombo || device.isGuideSpent) return {};
    device.isGuideSpent = true;
    return {input(id, "summon")};
  }

  if (mode_ == Mode::Desktop) {
    if (device.kind == DeviceKind::Remote)
      return control == Control::Menu ? Actions{input(id, "home")} : Actions{};
    if (!device.guideSince) return {};
    std::optional<Action> chord;
    if (control == Control::LeftShoulder) chord = input(id, "workspace_prev");
    else if (control == Control::RightShoulder) chord = input(id, "workspace_next");
    else if (control == Control::Up) chord = tap(id, EmitKey::VolumeUp);
    else if (control == Control::Down) chord = tap(id, EmitKey::VolumeDown);
    if (!chord) return {};
    device.isGuideSpent = true;
    return {*chord};
  }

  // The remaining modes grab remotes, so their media keys have to be passed on.
  if (const auto key = mediaKey(control)) return {tap(id, *key)};

  if (isNavigating()) {
    if (navName(control)) return navigate(id, control, nowMs);
    const char* name = mode_ == Mode::Osk ? oskName(control) : couchName(control);
    return name ? Actions{input(id, name)} : Actions{};
  }

  if (const auto button = mouseButton(control)) {
    if (mouseHeldBy_.count(*button)) return {};
    mouseHeldBy_[*button] = id;
    return {mouse(id, *button, true)};
  }
  if (device.kind == DeviceKind::Gamepad) {
    switch (control) {
      case Control::Up: return {tap(id, EmitKey::Up)};
      case Control::Down: return {tap(id, EmitKey::Down)};
      case Control::Left: return {tap(id, EmitKey::Left)};
      case Control::Right: return {tap(id, EmitKey::Right)};
      default: break;
    }
  }
  switch (control) {
    case Control::LeftShoulder: return {input(id, "workspace_prev")};
    case Control::RightShoulder: return {input(id, "workspace_next")};
    case Control::Y:
    case Control::Menu: return {input(id, "osk")};
    default: return {};
  }
}

ActionRouter::Actions ActionRouter::navigate(const std::string& id, Control control, int64_t nowMs) {
  repeat_ = Repeat{id, control, nowMs + config_.navRepeatDelayMs};
  return {input(id, navName(control))};
}

ActionRouter::Actions ActionRouter::onKernelRepeat(const std::string& deviceId, Control control) {
  const bool isGrabbing = mode_ != Mode::Desktop && mode_ != Mode::Passthrough;
  if (!isGrabbing || (control != Control::VolumeUp && control != Control::VolumeDown)) return {};
  return {tap(deviceId, *mediaKey(control))};
}

ActionRouter::Actions ActionRouter::onLeftStick(const std::string& deviceId, double x, double y, int64_t nowMs) {
  Device& device = devices_[deviceId];
  const double extent = std::max(std::abs(x), std::abs(y));
  const double threshold = device.stickDirection ? kStickRelease : kStickPress;

  std::optional<Control> direction;
  if (extent >= threshold) {
    if (std::abs(x) > std::abs(y)) direction = x > 0 ? Control::Right : Control::Left;
    else direction = y > 0 ? Control::Down : Control::Up;
  }
  if (direction == device.stickDirection) return {};

  if (device.stickDirection && repeat_ && repeat_->deviceId == deviceId &&
      repeat_->control == *device.stickDirection)
    repeat_.reset();
  device.stickDirection = direction;
  if (!direction || !isNavigating()) return {};
  return navigate(deviceId, *direction, nowMs);
}

ActionRouter::Actions ActionRouter::onTimer(int64_t nowMs) {
  Actions out;
  if (repeat_ && nowMs >= repeat_->dueMs) {
    out.push_back(input(repeat_->deviceId, navName(repeat_->control), true));
    repeat_->dueMs = nowMs + config_.navRepeatIntervalMs;
  }

  for (auto& [id, device] : devices_) {
    if (!device.guideSince || device.isGuideSpent || nowMs - *device.guideSince < holdMs()) continue;
    device.isGuideSpent = true;
    switch (mode_) {
      case Mode::Desktop: append(out, setMode(Mode::Pointer, "guide_hold")); break;
      case Mode::Pointer: append(out, setMode(Mode::Desktop, "guide_hold")); break;
      case Mode::Passthrough: out.push_back(input(id, "summon")); break;
      default: out.push_back(input(id, "home")); break;
    }
  }
  return out;
}

ActionRouter::Actions ActionRouter::removeDevice(const std::string& deviceId) {
  Actions out;
  for (auto held = mouseHeldBy_.begin(); held != mouseHeldBy_.end();) {
    if (held->second == deviceId) {
      out.push_back(mouse(deviceId, held->first, false));
      held = mouseHeldBy_.erase(held);
    } else {
      ++held;
    }
  }
  if (repeat_ && repeat_->deviceId == deviceId) repeat_.reset();
  devices_.erase(deviceId);
  return out;
}

std::optional<int64_t> ActionRouter::nextDeadline() const {
  std::optional<int64_t> next;
  const auto consider = [&next](int64_t due) { next = next ? std::min(*next, due) : due; };
  if (repeat_) consider(repeat_->dueMs);
  for (const auto& [id, device] : devices_)
    if (device.guideSince && !device.isGuideSpent) consider(*device.guideSince + holdMs());
  return next;
}

void ActionRouter::fillPointerInput(PointerInput& input) const {
  for (const auto& [id, device] : devices_) {
    const auto isHeld = [&held = device.held](Control control) { return held.count(control) > 0; };
    input.isFine = input.isFine || isHeld(Control::LeftTrigger);
    input.isFast = input.isFast || isHeld(Control::RightTrigger);
    if (device.kind != DeviceKind::Remote) continue;
    input.padX += isHeld(Control::Right) - isHeld(Control::Left);
    input.padY += isHeld(Control::Down) - isHeld(Control::Up);
  }
}

}  // namespace couch
