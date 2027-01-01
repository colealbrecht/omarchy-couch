#include <gtest/gtest.h>
#include <linux/input-event-codes.h>
#include <linux/input.h>

#include "RemoteClassifier.hpp"

using namespace couch;

namespace {

NodeTraits node(uint16_t bus, std::initializer_list<unsigned> keys, const char* name = "Device") {
  NodeTraits traits;
  traits.bus = bus;
  traits.name = name;
  traits.keyBits.resize(KEY_CNT / 64);
  for (unsigned code : keys) traits.keyBits[code / 64] |= 1ull << (code % 64);
  return traits;
}

NodeTraits keyboard(uint16_t bus) {
  NodeTraits traits = node(bus, {KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_ENTER, KEY_HOME, KEY_MENU});
  for (unsigned code = KEY_Q; code <= KEY_M; ++code) traits.keyBits[code / 64] |= 1ull << (code % 64);
  return traits;
}

NodeTraits remote(uint16_t bus = BUS_BLUETOOTH) {
  return node(bus, {KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_SELECT, KEY_BACK, KEY_HOMEPAGE, KEY_VOLUMEUP});
}

NodeTraits consumerControl() {
  return node(BUS_BLUETOOTH, {KEY_HOMEPAGE, KEY_BACK, KEY_PLAYPAUSE, KEY_VOLUMEUP});
}

}  // namespace

TEST(RemoteClassifier, Classify_BuiltInKeyboard_IsRejectedEvenWhenAskedFor) {
  EXPECT_FALSE(classify({keyboard(BUS_I8042)}, Role::Auto).isRemote);
  EXPECT_FALSE(classify({keyboard(BUS_I8042)}, Role::Remote).isRemote);
  EXPECT_FALSE(classify({keyboard(BUS_HOST)}, Role::Remote).isRemote);
}

TEST(RemoteClassifier, Classify_BluetoothDeskKeyboard_IsRejected) {
  EXPECT_EQ(classify({keyboard(BUS_BLUETOOTH)}, Role::Auto).reason, "full_keyboard");
}

TEST(RemoteClassifier, Classify_KeyboardWithConsumerControlNode_IsRejectedWhole) {
  EXPECT_FALSE(classify({consumerControl(), keyboard(BUS_BLUETOOTH)}, Role::Auto).isRemote);
  EXPECT_FALSE(classify({keyboard(BUS_BLUETOOTH), consumerControl()}, Role::Auto).isRemote);
}

TEST(RemoteClassifier, Classify_UsbKeyboard_IsRejected) {
  EXPECT_EQ(classify({keyboard(BUS_USB)}, Role::Auto).reason, "not_bluetooth");
}

TEST(RemoteClassifier, Classify_BluetoothRemote_IsAccepted) {
  EXPECT_TRUE(classify({remote()}, Role::Auto).isRemote);
  EXPECT_TRUE(classify({consumerControl()}, Role::Auto).isRemote);
}

TEST(RemoteClassifier, Classify_Headphones_AreRejected) {
  const NodeTraits avrcp =
      node(BUS_BLUETOOTH, {KEY_PLAYPAUSE, KEY_NEXTSONG, KEY_PREVIOUSSONG, KEY_VOLUMEUP, KEY_VOLUMEDOWN});
  EXPECT_FALSE(classify({avrcp}, Role::Auto).isRemote);
}

TEST(RemoteClassifier, Classify_ExplicitRole_Wins) {
  EXPECT_FALSE(classify({remote()}, Role::Ignore).isRemote);
  EXPECT_FALSE(classify({remote()}, Role::Gamepad).isRemote);
  EXPECT_TRUE(classify({remote(BUS_USB)}, Role::Remote).isRemote);
  // A remote with a keyboard on its back looks like a keyboard until told.
  EXPECT_TRUE(classify({keyboard(BUS_BLUETOOTH)}, Role::Remote).isRemote);
}

TEST(RemoteClassifier, Classify_Gamepad_IsLeftToSdl) {
  NodeTraits pad = remote();
  pad.isJoystick = true;
  EXPECT_FALSE(classify({pad}, Role::Auto).isRemote);
  EXPECT_FALSE(classify({pad}, Role::Remote).isRemote);
}

TEST(RemoteClassifier, Classify_OwnVirtualDevice_IsNeverFollowed) {
  NodeTraits own = remote();
  own.name = kVirtualDeviceName;
  EXPECT_FALSE(classify({own}, Role::Remote).isRemote);
}

TEST(RemoteClassifier, ParseCapabilities_HighestWordFirst) {
  const auto bits = parseCapabilities("4 0 8000000000000001\n");
  ASSERT_EQ(bits.size(), 3u);
  EXPECT_EQ(bits[0], 0x8000000000000001u);
  EXPECT_EQ(bits[2], 4u);
  EXPECT_TRUE(parseCapabilities("zz").empty());
}

TEST(RemoteClassifier, DeviceIdFor_BusAndAddress) {
  EXPECT_EQ(deviceIdFor(BUS_BLUETOOTH, 1, 2, "AA:BB:CC:DD:EE:FF"), "bt:aa:bb:cc:dd:ee:ff");
  EXPECT_EQ(deviceIdFor(BUS_USB, 0x45e, 0x28e, ""), "usb:045e:028e");
  EXPECT_EQ(deviceIdFor(BUS_BLUETOOTH, 1, 2, "not-a-mac"), "hid:0005:0001:0002");
}

TEST(RemoteClassifier, DeviceIdFor_SameNumbersOnAnotherBus_DoNotCollide) {
  EXPECT_NE(deviceIdFor(BUS_BLUETOOTH, 1, 1, ""), deviceIdFor(BUS_I8042, 1, 1, ""));
}
