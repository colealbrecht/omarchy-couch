#pragma once

namespace couch {

struct PointerConfig {
  double deadzone = 0.18;
  double speed = 1400.0;       // px/s at full deflection
  double scrollSpeed = 12.0;   // wheel notches/s at full deflection
};

struct PointerInput {
  double moveX = 0, moveY = 0;      // left stick, -1..1, down positive
  double scrollX = 0, scrollY = 0;  // right stick
  double padX = 0, padY = 0;        // D-pad as a direction, for remotes
  bool isFine = false;
  bool isFast = false;
};

struct PointerDelta {
  int dx = 0, dy = 0;
  // 120 units to a notch, as REL_WHEEL_HI_RES counts. Positive scrolls up/right.
  int wheel = 0, hwheel = 0;
};

// Turns held sticks into pointer motion. Fractions of a pixel carry over, so
// a barely tilted stick still moves the pointer, just slowly.
class PointerController {
 public:
  explicit PointerController(PointerConfig config = {}) : config_(config) {}

  void setConfig(PointerConfig config) { config_ = config; }
  PointerDelta update(const PointerInput& input, double seconds);
  bool isActive(const PointerInput& input) const;
  void reset();

 private:
  PointerConfig config_;
  double heldSeconds_ = 0;
  double padSeconds_ = 0;
  double restX_ = 0, restY_ = 0, restWheel_ = 0, restHwheel_ = 0;
};

}  // namespace couch
