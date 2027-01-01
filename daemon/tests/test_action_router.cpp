#include <gtest/gtest.h>

#include "ActionRouter.hpp"

using namespace couch;

namespace {

constexpr const char* kPad = "bt:aa:bb:cc:dd:ee:ff";
constexpr const char* kRemote = "bt:11:22:33:44:55:66";

// What came out, as words: "home", "mode:pointer", "key:4", "mouse:0+".
std::vector<std::string> words(const ActionRouter::Actions& actions) {
  std::vector<std::string> out;
  for (const Action& action : actions) {
    switch (action.type) {
      case Action::Type::Input: out.push_back(action.name + (action.isRepeat ? "*" : "")); break;
      case Action::Type::ModeChange: out.push_back("mode:" + std::string(modeName(action.mode))); break;
      case Action::Type::KeyTap: out.push_back("key:" + std::to_string(static_cast<int>(action.key))); break;
      case Action::Type::Mouse:
        out.push_back("mouse:" + std::to_string(static_cast<int>(action.button)) + (action.isDown ? "+" : "-"));
        break;
    }
  }
  return out;
}

std::string key(EmitKey key) { return "key:" + std::to_string(static_cast<int>(key)); }

using Words = std::vector<std::string>;

class RouterTest : public ::testing::Test {
 protected:
  Words press(Control control, int64_t at = 0) {
    return words(router.onControl(kPad, DeviceKind::Gamepad, control, true, at));
  }
  Words release(Control control, int64_t at = 0) {
    return words(router.onControl(kPad, DeviceKind::Gamepad, control, false, at));
  }
  Words remotePress(Control control, int64_t at = 0) {
    return words(router.onControl(kRemote, DeviceKind::Remote, control, true, at));
  }
  Words remoteRelease(Control control, int64_t at = 0) {
    return words(router.onControl(kRemote, DeviceKind::Remote, control, false, at));
  }
  void enter(Mode mode) { router.setMode(mode, "test"); }

  ActionRouter router;
};

}  // namespace

TEST_F(RouterTest, Desktop_GuideTap_GoesHome) {
  EXPECT_EQ(press(Control::Guide, 0), Words{});
  EXPECT_EQ(router.nextDeadline(), 600);
  EXPECT_EQ(release(Control::Guide, 200), Words{"home"});
  EXPECT_EQ(router.nextDeadline(), std::nullopt);
}

TEST_F(RouterTest, Desktop_GuideHold_TogglesPointerAndReleaseDoesNothing) {
  press(Control::Guide, 0);
  EXPECT_EQ(words(router.onTimer(599)), Words{});
  EXPECT_EQ(words(router.onTimer(600)), Words{"mode:pointer"});
  EXPECT_EQ(release(Control::Guide, 900), Words{});
  EXPECT_EQ(router.mode(), Mode::Pointer);
}

TEST_F(RouterTest, Desktop_GameButtons_AreLeftAlone) {
  for (Control control : {Control::A, Control::B, Control::Up, Control::LeftShoulder, Control::Start}) {
    EXPECT_EQ(press(control), Words{});
    EXPECT_EQ(release(control), Words{});
  }
  EXPECT_EQ(words(router.onLeftStick(kPad, 1, 0, 0)), Words{});
}

TEST_F(RouterTest, Desktop_GuideChords_ActWithoutGoingHome) {
  press(Control::Guide, 0);
  EXPECT_EQ(press(Control::RightShoulder, 50), Words{"workspace_next"});
  release(Control::RightShoulder, 80);
  EXPECT_EQ(press(Control::LeftShoulder, 100), Words{"workspace_prev"});
  EXPECT_EQ(press(Control::Up, 150), Words{key(EmitKey::VolumeUp)});
  EXPECT_EQ(press(Control::Down, 200), Words{key(EmitKey::VolumeDown)});
  EXPECT_EQ(words(router.onTimer(5000)), Words{});
  EXPECT_EQ(release(Control::Guide, 5100), Words{});
}

TEST_F(RouterTest, Desktop_RemoteMediaKeys_AreNotRepeatedByUs) {
  EXPECT_EQ(remotePress(Control::VolumeUp), Words{});
  EXPECT_EQ(words(router.onKernelRepeat(kRemote, Control::VolumeUp)), Words{});
  EXPECT_EQ(remotePress(Control::Menu), Words{"home"});
}

TEST_F(RouterTest, CouchUi_Buttons_MapToActions) {
  enter(Mode::CouchUi);
  EXPECT_EQ(press(Control::A), Words{"accept"});
  EXPECT_EQ(press(Control::B), Words{"back"});
  EXPECT_EQ(press(Control::X), Words{"context"});
  EXPECT_EQ(press(Control::Y), Words{"search"});
  EXPECT_EQ(press(Control::LeftShoulder), Words{"tab_prev"});
  EXPECT_EQ(press(Control::RightShoulder), Words{"tab_next"});
  EXPECT_EQ(press(Control::Start), Words{"quick_settings"});
  press(Control::Guide, 0);
  EXPECT_EQ(release(Control::Guide, 100), Words{"home"});
}

TEST_F(RouterTest, CouchUi_HeldDirection_RepeatsUntilReleased) {
  enter(Mode::CouchUi);
  EXPECT_EQ(press(Control::Right, 0), Words{"nav_right"});
  EXPECT_EQ(words(router.onTimer(399)), Words{});
  EXPECT_EQ(words(router.onTimer(400)), Words{"nav_right*"});
  EXPECT_EQ(words(router.onTimer(510)), Words{"nav_right*"});
  release(Control::Right, 520);
  EXPECT_EQ(words(router.onTimer(2000)), Words{});
}

TEST_F(RouterTest, CouchUi_Stick_NavigatesWithHysteresis) {
  enter(Mode::CouchUi);
  EXPECT_EQ(words(router.onLeftStick(kPad, 0.5, 0, 0)), Words{});
  EXPECT_EQ(words(router.onLeftStick(kPad, 0.6, 0.1, 0)), Words{"nav_right"});
  EXPECT_EQ(words(router.onLeftStick(kPad, 0.45, 0, 10)), Words{});
  EXPECT_EQ(words(router.onLeftStick(kPad, 0.1, 0, 20)), Words{});
  EXPECT_EQ(router.nextDeadline(), std::nullopt);
  EXPECT_EQ(words(router.onLeftStick(kPad, 0, -0.9, 30)), Words{"nav_up"});
}

TEST_F(RouterTest, CouchUi_RemoteMediaKeys_ArePassedOn) {
  enter(Mode::CouchUi);
  EXPECT_EQ(remotePress(Control::VolumeUp), Words{key(EmitKey::VolumeUp)});
  EXPECT_EQ(words(router.onKernelRepeat(kRemote, Control::VolumeUp)), Words{key(EmitKey::VolumeUp)});
  EXPECT_EQ(remotePress(Control::PlayPause), Words{key(EmitKey::PlayPause)});
  EXPECT_EQ(remotePress(Control::Menu), Words{"quick_settings"});
}

TEST_F(RouterTest, Osk_Buttons_MapToTyping) {
  enter(Mode::Osk);
  EXPECT_EQ(press(Control::A), Words{"accept"});
  EXPECT_EQ(press(Control::X), Words{"backspace"});
  EXPECT_EQ(press(Control::Y), Words{"space"});
  EXPECT_EQ(press(Control::LeftShoulder), Words{"shift"});
  EXPECT_EQ(press(Control::RightShoulder), Words{"symbols"});
  EXPECT_EQ(press(Control::Start), Words{"submit"});
  EXPECT_EQ(press(Control::B), Words{"back"});
  EXPECT_EQ(press(Control::Left), Words{"nav_left"});
}

TEST_F(RouterTest, Pointer_Buttons_ClickAndRelease) {
  enter(Mode::Pointer);
  EXPECT_EQ(press(Control::A), Words{"mouse:0+"});
  EXPECT_EQ(release(Control::A), Words{"mouse:0-"});
  EXPECT_EQ(press(Control::B), Words{"mouse:1+"});
  EXPECT_EQ(press(Control::X), Words{"mouse:2+"});
  EXPECT_EQ(press(Control::Y), Words{"osk"});
  EXPECT_EQ(press(Control::RightShoulder), Words{"workspace_next"});
}

TEST_F(RouterTest, Pointer_LeftWhileDragging_LetsGoOfTheButton) {
  enter(Mode::Pointer);
  press(Control::A);
  EXPECT_EQ(words(router.setMode(Mode::CouchUi, "test")), (Words{"mouse:0-", "mode:couch_ui"}));
  EXPECT_EQ(release(Control::A), Words{});
}

TEST_F(RouterTest, Pointer_DeviceLostWhileDragging_LetsGoOfTheButton) {
  enter(Mode::Pointer);
  press(Control::A);
  EXPECT_EQ(words(router.removeDevice(kPad)), Words{"mouse:0-"});
}

TEST_F(RouterTest, Pointer_GuideTap_ReturnsToDesktop) {
  enter(Mode::Pointer);
  press(Control::Guide, 0);
  EXPECT_EQ(release(Control::Guide, 100), Words{"mode:desktop"});
}

TEST_F(RouterTest, Pointer_RemotePadAndTriggers_FeedThePointer) {
  enter(Mode::Pointer);
  remotePress(Control::Left);
  press(Control::LeftTrigger);
  PointerInput input;
  router.fillPointerInput(input);
  EXPECT_EQ(input.padX, -1);
  EXPECT_TRUE(input.isFine);
  EXPECT_FALSE(input.isFast);
  EXPECT_EQ(remotePress(Control::A), Words{"mouse:0+"});
}

TEST_F(RouterTest, Passthrough_EverythingButALongGuideHold_IsIgnored) {
  enter(Mode::Passthrough);
  EXPECT_EQ(press(Control::A), Words{});
  EXPECT_EQ(press(Control::Up), Words{});
  press(Control::Guide, 0);
  EXPECT_EQ(release(Control::Guide, 700), Words{});
  press(Control::Guide, 1000);
  EXPECT_EQ(words(router.onTimer(2499)), Words{});
  EXPECT_EQ(words(router.onTimer(2500)), Words{"summon"});
  EXPECT_EQ(release(Control::Guide, 2600), Words{});
}

TEST_F(RouterTest, Passthrough_EmergencyChord_SummonsInAnyOrder) {
  enter(Mode::Passthrough);
  press(Control::Back);
  press(Control::Start);
  EXPECT_EQ(press(Control::Guide), Words{"summon"});
  for (Control control : {Control::Back, Control::Start, Control::Guide}) release(control);

  press(Control::Guide);
  press(Control::Start);
  EXPECT_EQ(press(Control::Back), Words{"summon"});
  EXPECT_EQ(words(router.onTimer(10000)), Words{});
}

TEST_F(RouterTest, SetMode_SameMode_SaysNothing) {
  EXPECT_EQ(words(router.setMode(Mode::Desktop, "test")), Words{});
}
