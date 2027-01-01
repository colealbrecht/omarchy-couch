#include <gtest/gtest.h>

#include "Config.hpp"

using namespace couch;

TEST(Config, ParseConfig_KnownSettings_AreRead) {
  Config config;
  ASSERT_TRUE(parseConfig(R"({"version":1,
    "input":{"deadzone":0.25,"pointerSpeed":900,"guideHoldMs":800,"rumble":false},
    "devices":{"bt:aa":{"role":"remote","name":"x"},"bt:bb":{"role":"ignore"}},
    "apps":{"games":[]}})", config));
  EXPECT_DOUBLE_EQ(config.pointer.deadzone, 0.25);
  EXPECT_DOUBLE_EQ(config.pointer.speed, 900);
  EXPECT_EQ(config.router.guideHoldMs, 800);
  EXPECT_FALSE(config.isRumbleEnabled);
  EXPECT_EQ(config.roleFor("bt:aa"), Role::Remote);
  EXPECT_EQ(config.roleFor("bt:bb"), Role::Ignore);
  EXPECT_EQ(config.roleFor("bt:cc"), Role::Auto);
}

TEST(Config, ParseConfig_OutOfRange_IsClamped) {
  Config config;
  ASSERT_TRUE(parseConfig(R"({"input":{"deadzone":5,"pointerSpeed":-1,"navRepeatIntervalMs":0}})", config));
  EXPECT_DOUBLE_EQ(config.pointer.deadzone, 0.6);
  EXPECT_DOUBLE_EQ(config.pointer.speed, 100);
  EXPECT_EQ(config.router.navRepeatIntervalMs, 30);
}

TEST(Config, ParseConfig_WrongTypes_KeepDefaults) {
  Config config;
  ASSERT_TRUE(parseConfig(R"({"input":{"deadzone":"big","rumble":1},"devices":{"a":5,"b":{"role":"boss"}}})", config));
  EXPECT_DOUBLE_EQ(config.pointer.deadzone, PointerConfig{}.deadzone);
  EXPECT_TRUE(config.isRumbleEnabled);
  EXPECT_TRUE(config.roles.empty());
}

TEST(Config, ParseConfig_NotAnObject_Fails) {
  Config config;
  EXPECT_FALSE(parseConfig("[]", config));
  EXPECT_FALSE(parseConfig("{oops", config));
  EXPECT_FALSE(parseConfig("", config));
}
