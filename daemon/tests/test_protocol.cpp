#include <gtest/gtest.h>

#include "Protocol.hpp"

using namespace couch;

namespace {
std::string errorOf(const std::string& line) { return parseCommand(line).error; }
}  // namespace

TEST(Protocol, ParseCommand_ValidCommands_AreAccepted) {
  const auto mode = parseCommand(R"({"cmd":"set_mode","mode":"couch_ui"})");
  ASSERT_TRUE(mode.command);
  EXPECT_EQ(mode.command->mode, Mode::CouchUi);

  const auto rumble = parseCommand(R"({"cmd":"rumble","deviceId":"*","weak":0.25,"strong":0.0,"durationMs":40})");
  ASSERT_TRUE(rumble.command);
  EXPECT_EQ(rumble.command->durationMs, 40);

  const auto key = parseCommand(R"({"cmd":"emit_key","key":"Enter"})");
  ASSERT_TRUE(key.command);
  EXPECT_EQ(key.command->keyCode, static_cast<unsigned>(KEY_ENTER));

  EXPECT_TRUE(parseCommand(R"({"cmd":"emit_text","text":"https://YouTube.com/?a=1&b"})").command);
  EXPECT_TRUE(parseCommand(R"({"cmd":"classify_device","id":"bt:aa","role":"remote"})").command);
  EXPECT_TRUE(parseCommand(R"({"cmd":"get_state"})").command);
}

TEST(Protocol, ParseCommand_Malformed_IsRefused) {
  EXPECT_EQ(errorOf("nonsense"), "invalid_json");
  EXPECT_EQ(errorOf("[1]"), "invalid_json");
  EXPECT_EQ(errorOf(R"({"cmd":"ping"} trailing)"), "invalid_json");
  EXPECT_EQ(errorOf("{}"), "missing_cmd");
  EXPECT_EQ(errorOf(R"({"cmd":"run_shell"})"), "unknown_cmd");
  EXPECT_EQ(errorOf(std::string(kMaxLineBytes + 1, ' ')), "line_too_long");
}

TEST(Protocol, ParseCommand_BadArguments_AreRefused) {
  EXPECT_EQ(errorOf(R"({"cmd":"set_mode","mode":"root"})"), "invalid_mode");
  EXPECT_EQ(errorOf(R"({"cmd":"set_mode","mode":3})"), "invalid_mode");
  EXPECT_EQ(errorOf(R"({"cmd":"emit_key","key":"Power"})"), "invalid_key");
  EXPECT_EQ(errorOf(R"({"cmd":"rumble","deviceId":"*","weak":9,"strong":0,"durationMs":40})"), "invalid_rumble");
  EXPECT_EQ(errorOf(R"({"cmd":"emit_text","text":")" + std::string(kMaxTextBytes + 1, 'a') + "\"}"), "invalid_text");
  EXPECT_EQ(errorOf(R"({"cmd":"emit_text","text":"é"})"), "unsupported_text");
  EXPECT_EQ(errorOf(R"({"cmd":"emit_text","text":"a\nb"})"), "unsupported_text");
}

TEST(Protocol, StrokeFor_EveryPrintableAscii_HasAKey) {
  for (char c = ' '; c <= '~'; ++c) EXPECT_TRUE(strokeFor(c)) << c;
  EXPECT_EQ(strokeFor('a')->code, static_cast<unsigned>(KEY_A));
  EXPECT_FALSE(strokeFor('a')->isShifted);
  EXPECT_TRUE(strokeFor('A')->isShifted);
  EXPECT_EQ(strokeFor('@')->code, static_cast<unsigned>(KEY_2));
  EXPECT_EQ(strokeFor(':')->code, static_cast<unsigned>(KEY_SEMICOLON));
}

TEST(Protocol, Events_HostileDeviceName_StaysOneEscapedLine) {
  const std::string event = deviceAddedEvent({"bt:aa", DeviceKind::Gamepad, "x\"\n{\"type\":\"input\"}", "xbox", 82});
  EXPECT_EQ(event.find('\n'), event.size() - 1);
  EXPECT_NE(event.find(R"("battery":82)"), std::string::npos);
  EXPECT_NE(event.find(R"(x\"\n{\"type)"), std::string::npos);
}
