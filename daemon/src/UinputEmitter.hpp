#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>

#include "ActionRouter.hpp"
#include "PointerController.hpp"
#include "Protocol.hpp"

struct libevdev_uinput;

namespace couch {

// The one virtual device everything is typed and pointed through.
class UinputEmitter {
 public:
  UinputEmitter();
  ~UinputEmitter();
  UinputEmitter(const UinputEmitter&) = delete;
  UinputEmitter& operator=(const UinputEmitter&) = delete;

  // False with a reason in error() when /dev/uinput can't be used.
  bool open();
  bool isOpen() const { return device_ != nullptr; }
  const std::string& error() const { return error_; }

  void tap(EmitKey key);
  void mouse(MouseButton button, bool isDown);
  void move(const PointerDelta& delta);

  // Typed a stroke at a time: a whole line at once overruns the compositor's
  // event buffer and letters go missing.
  void queue(KeyStroke stroke) { strokes_.push_back(stroke); }
  void onTimer(int64_t nowMs);
  std::optional<int64_t> nextDeadline() const;

 private:
  void write(unsigned type, unsigned code, int value);
  void sync();
  void stroke(KeyStroke stroke);

  libevdev_uinput* device_ = nullptr;
  std::string error_;
  std::deque<KeyStroke> strokes_;
  int64_t nextStrokeMs_ = 0;
  int wheelRest_ = 0, hwheelRest_ = 0;
};

}  // namespace couch
