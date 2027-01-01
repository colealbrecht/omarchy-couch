#include "UinputEmitter.hpp"

#include <libevdev/libevdev-uinput.h>
#include <libevdev/libevdev.h>

#include <cstring>

#include "RemoteClassifier.hpp"

namespace couch {
namespace {

constexpr int64_t kStrokeIntervalMs = 6;

unsigned codeFor(EmitKey key) {
  switch (key) {
    case EmitKey::Up: return KEY_UP;
    case EmitKey::Down: return KEY_DOWN;
    case EmitKey::Left: return KEY_LEFT;
    case EmitKey::Right: return KEY_RIGHT;
    case EmitKey::VolumeUp: return KEY_VOLUMEUP;
    case EmitKey::VolumeDown: return KEY_VOLUMEDOWN;
    case EmitKey::Mute: return KEY_MUTE;
    case EmitKey::PlayPause: return KEY_PLAYPAUSE;
    case EmitKey::NextTrack: return KEY_NEXTSONG;
    case EmitKey::PreviousTrack: return KEY_PREVIOUSSONG;
  }
  return KEY_RESERVED;
}

unsigned codeFor(MouseButton button) {
  switch (button) {
    case MouseButton::Left: return BTN_LEFT;
    case MouseButton::Right: return BTN_RIGHT;
    case MouseButton::Middle: return BTN_MIDDLE;
  }
  return BTN_LEFT;
}

}  // namespace

UinputEmitter::UinputEmitter() = default;

UinputEmitter::~UinputEmitter() {
  // Destroying the device releases whatever it still holds down.
  if (device_) libevdev_uinput_destroy(device_);
}

bool UinputEmitter::open() {
  libevdev* description = libevdev_new();
  libevdev_set_name(description, kVirtualDeviceName);
  libevdev_set_id_bustype(description, BUS_VIRTUAL);

  const auto enable = [description](unsigned type, std::initializer_list<unsigned> codes) {
    libevdev_enable_event_type(description, type);
    for (unsigned code : codes) libevdev_enable_event_code(description, type, code, nullptr);
  };
  enable(EV_REL, {REL_X, REL_Y, REL_WHEEL, REL_HWHEEL, REL_WHEEL_HI_RES, REL_HWHEEL_HI_RES});
  enable(EV_KEY, {BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, KEY_HOME, KEY_END, KEY_PAGEUP, KEY_PAGEDOWN, KEY_DELETE,
                  KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_MUTE, KEY_VOLUMEUP, KEY_VOLUMEDOWN, KEY_PLAYPAUSE,
                  KEY_NEXTSONG, KEY_PREVIOUSSONG});
  // The main block of a keyboard, Escape to Space.
  for (unsigned code = KEY_ESC; code <= KEY_SPACE; ++code)
    libevdev_enable_event_code(description, EV_KEY, code, nullptr);

  const int result = libevdev_uinput_create_from_device(description, LIBEVDEV_UINPUT_OPEN_MANAGED, &device_);
  libevdev_free(description);
  if (result != 0) {
    device_ = nullptr;
    error_ = std::strerror(-result);
  }
  return result == 0;
}

void UinputEmitter::write(unsigned type, unsigned code, int value) {
  if (device_) libevdev_uinput_write_event(device_, type, code, value);
}

void UinputEmitter::sync() { write(EV_SYN, SYN_REPORT, 0); }

void UinputEmitter::stroke(KeyStroke stroke) {
  if (stroke.isShifted) {
    write(EV_KEY, KEY_LEFTSHIFT, 1);
    sync();
  }
  write(EV_KEY, stroke.code, 1);
  sync();
  write(EV_KEY, stroke.code, 0);
  sync();
  if (stroke.isShifted) {
    write(EV_KEY, KEY_LEFTSHIFT, 0);
    sync();
  }
}

void UinputEmitter::tap(EmitKey key) { stroke({codeFor(key), false}); }

void UinputEmitter::mouse(MouseButton button, bool isDown) {
  write(EV_KEY, codeFor(button), isDown);
  sync();
}

void UinputEmitter::move(const PointerDelta& delta) {
  if (!delta.dx && !delta.dy && !delta.wheel && !delta.hwheel) return;
  if (delta.dx) write(EV_REL, REL_X, delta.dx);
  if (delta.dy) write(EV_REL, REL_Y, delta.dy);

  // High-resolution for what understands it, whole notches for the rest.
  const auto scroll = [this](int units, int& rest, unsigned fine, unsigned coarse) {
    if (!units) return;
    write(EV_REL, fine, units);
    rest += units;
    if (const int notches = rest / 120) {
      write(EV_REL, coarse, notches);
      rest -= notches * 120;
    }
  };
  scroll(delta.wheel, wheelRest_, REL_WHEEL_HI_RES, REL_WHEEL);
  scroll(delta.hwheel, hwheelRest_, REL_HWHEEL_HI_RES, REL_HWHEEL);
  sync();
}

void UinputEmitter::onTimer(int64_t nowMs) {
  if (strokes_.empty() || nowMs < nextStrokeMs_) return;
  stroke(strokes_.front());
  strokes_.pop_front();
  nextStrokeMs_ = nowMs + kStrokeIntervalMs;
}

std::optional<int64_t> UinputEmitter::nextDeadline() const {
  return strokes_.empty() ? std::nullopt : std::optional(nextStrokeMs_);
}

}  // namespace couch
