#include "PointerController.hpp"

#include <algorithm>
#include <cmath>

namespace couch {
namespace {

// A stall (suspend, a debugger) must not fling the pointer across the screen.
constexpr double kMaxStepSeconds = 0.05;
constexpr double kEdge = 0.95;
constexpr double kAccelSeconds = 0.6;
constexpr double kAccelGain = 0.6;
constexpr double kPadRampSeconds = 0.9;
constexpr double kPadStart = 0.15;

struct Vec {
  double x = 0, y = 0, magnitude = 0;
};

// Radial, so a diagonal leaves the deadzone at the same tilt as an axis does.
// The result is a unit direction and a 0..1 magnitude rescaled past the edge.
Vec deadzoned(double x, double y, double deadzone) {
  if (!std::isfinite(x) || !std::isfinite(y)) return {};
  const double raw = std::hypot(x, y);
  if (raw <= deadzone || raw == 0) return {};
  return {x / raw, y / raw, std::min(1.0, (raw - deadzone) / (1.0 - deadzone))};
}

int takeWhole(double& rest) {
  const double whole = std::trunc(rest);
  rest -= whole;
  return static_cast<int>(whole);
}

}  // namespace

bool PointerController::isActive(const PointerInput& input) const {
  return deadzoned(input.moveX, input.moveY, config_.deadzone).magnitude > 0 ||
         deadzoned(input.scrollX, input.scrollY, config_.deadzone).magnitude > 0 ||
         input.padX != 0 || input.padY != 0;
}

void PointerController::reset() {
  heldSeconds_ = padSeconds_ = 0;
  restX_ = restY_ = restWheel_ = restHwheel_ = 0;
}

PointerDelta PointerController::update(const PointerInput& input, double seconds) {
  const double dt = std::clamp(seconds, 0.0, kMaxStepSeconds);
  const double modifier = input.isFine ? 0.35 : input.isFast ? 2.0 : 1.0;

  const Vec move = deadzoned(input.moveX, input.moveY, config_.deadzone);
  heldSeconds_ = move.magnitude >= kEdge ? heldSeconds_ + dt : 0;
  const double accel = 1.0 + kAccelGain * std::min(1.0, heldSeconds_ / kAccelSeconds);
  const double stickSpeed = config_.speed * std::pow(move.magnitude, 3) * accel * modifier;
  restX_ += move.x * stickSpeed * dt;
  restY_ += move.y * stickSpeed * dt;

  const Vec pad = deadzoned(input.padX, input.padY, 0);
  if (pad.magnitude > 0) {
    padSeconds_ += dt;
    const double ramp = kPadStart + (1 - kPadStart) * std::min(1.0, padSeconds_ / kPadRampSeconds);
    restX_ += pad.x * config_.speed * ramp * modifier * dt;
    restY_ += pad.y * config_.speed * ramp * modifier * dt;
  } else {
    padSeconds_ = 0;
  }

  const Vec scroll = deadzoned(input.scrollX, input.scrollY, config_.deadzone);
  const double scrollUnits = config_.scrollSpeed * 120 * scroll.magnitude * scroll.magnitude * dt;
  restWheel_ -= scroll.y * scrollUnits;
  restHwheel_ += scroll.x * scrollUnits;

  return {takeWhole(restX_), takeWhole(restY_), takeWhole(restWheel_), takeWhole(restHwheel_)};
}

}  // namespace couch
