#include <gtest/gtest.h>

#include "PointerController.hpp"

using couch::PointerController;
using couch::PointerDelta;
using couch::PointerInput;

namespace {

PointerInput moving(double x, double y) {
  PointerInput input;
  input.moveX = x;
  input.moveY = y;
  return input;
}

PointerDelta run(PointerController& pointer, const PointerInput& input, int ticks) {
  PointerDelta total;
  for (int i = 0; i < ticks; ++i) {
    const PointerDelta delta = pointer.update(input, 0.008);
    total.dx += delta.dx;
    total.dy += delta.dy;
    total.wheel += delta.wheel;
    total.hwheel += delta.hwheel;
  }
  return total;
}

}  // namespace

TEST(PointerController, Update_StickInsideDeadzone_DoesNotMove) {
  PointerController pointer;
  const PointerInput input = moving(0.12, -0.12);
  EXPECT_FALSE(pointer.isActive(input));
  const PointerDelta delta = run(pointer, input, 200);
  EXPECT_EQ(delta.dx, 0);
  EXPECT_EQ(delta.dy, 0);
}

TEST(PointerController, Update_SlightTilt_CarriesFractionsOver) {
  PointerController pointer;
  const PointerInput input = moving(0.4, 0);
  EXPECT_EQ(pointer.update(input, 0.008).dx, 0);
  EXPECT_GT(run(pointer, input, 200).dx, 5);
}

TEST(PointerController, Update_HalfTilt_IsFarSlowerThanHalfSpeed) {
  PointerController half, full;
  const int halfDistance = run(half, moving(0.59, 0), 50).dx;
  const int fullDistance = run(full, moving(1, 0), 50).dx;
  EXPECT_GT(halfDistance, 0);
  EXPECT_LT(halfDistance * 5, fullDistance);
}

TEST(PointerController, Update_HeldAtTheEdge_Accelerates) {
  PointerController pointer;
  const int early = run(pointer, moving(1, 0), 20).dx;
  run(pointer, moving(1, 0), 80);
  EXPECT_GT(run(pointer, moving(1, 0), 20).dx, early * 1.3);
}

TEST(PointerController, Update_DiagonalBeyondRange_IsNotFasterThanAnAxis) {
  PointerController diagonal, straight;
  const PointerDelta moved = run(diagonal, moving(1, 1), 50);
  const int distance = run(straight, moving(1, 0), 50).dx;
  EXPECT_EQ(moved.dx, moved.dy);
  EXPECT_LE(moved.dx, distance * 0.72);
}

TEST(PointerController, Update_AfterAStall_ClampsTheStep) {
  PointerController pointer;
  EXPECT_LE(pointer.update(moving(1, 0), 30.0).dx, 120);
}

TEST(PointerController, Update_Modifiers_ChangeSpeed) {
  PointerController normal, fine, fast;
  PointerInput input = moving(1, 0);
  const int base = run(normal, input, 30).dx;
  input.isFine = true;
  EXPECT_LT(run(fine, input, 30).dx, base / 2);
  input.isFine = false;
  input.isFast = true;
  EXPECT_GT(run(fast, input, 30).dx, base * 1.8);
}

TEST(PointerController, Update_ScrollStickDown_AccumulatesNegativeWheel) {
  PointerController pointer;
  PointerInput input;
  input.scrollY = 1;
  EXPECT_TRUE(pointer.isActive(input));
  // 12 notches a second, 120 units each, for a second.
  EXPECT_NEAR(run(pointer, input, 125).wheel, -1440, 5);
}

TEST(PointerController, Update_RemotePadHeld_RampsUp) {
  PointerController pointer;
  PointerInput input;
  input.padX = -1;
  const int early = run(pointer, input, 10).dx;
  run(pointer, input, 110);
  EXPECT_LT(early, 0);
  EXPECT_LT(run(pointer, input, 10).dx, early * 3);
}

TEST(PointerController, Reset_DropsCarriedFractions) {
  PointerController pointer;
  for (int i = 0; i < 3; ++i) pointer.update(moving(0.4, 0), 0.008);
  pointer.reset();
  EXPECT_EQ(pointer.update(moving(0.3, 0), 0.008).dx, 0);
}
