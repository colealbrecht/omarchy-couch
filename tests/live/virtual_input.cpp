// Plugs in a pretend Xbox pad or Bluetooth remote, and plays the script on
// stdin into it, so the daemon can be tried end to end without hardware.
//
//   virtual_input pad|remote <<< "tap guide; wait 500; stick 1 0"
//
//   tap <key> | down <key> | up <key> | stick <x> <y> | wait <ms>

#include <libevdev/libevdev-uinput.h>
#include <libevdev/libevdev.h>

#include <chrono>
#include <cstdio>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <thread>

namespace {

const std::map<std::string, unsigned> kPadKeys = {
    {"a", BTN_A},     {"b", BTN_B},         {"x", BTN_X},       {"y", BTN_Y},         {"lb", BTN_TL},
    {"rb", BTN_TR},   {"back", BTN_SELECT}, {"start", BTN_START}, {"guide", BTN_MODE}, {"l3", BTN_THUMBL},
    {"r3", BTN_THUMBR}};
const std::map<std::string, unsigned> kRemoteKeys = {
    {"up", KEY_UP},     {"down", KEY_DOWN},     {"left", KEY_LEFT},         {"right", KEY_RIGHT},
    {"ok", KEY_SELECT}, {"back", KEY_BACK},     {"home", KEY_HOMEPAGE},     {"menu", KEY_MENU},
    {"volup", KEY_VOLUMEUP}, {"play", KEY_PLAYPAUSE}};

void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

void axis(libevdev* device, unsigned code, int low, int high) {
  input_absinfo info{};
  info.minimum = low;
  info.maximum = high;
  libevdev_enable_event_code(device, EV_ABS, code, &info);
}

}  // namespace

int main(int argc, char** argv) {
  const std::string kind = argc == 2 ? argv[1] : "";
  if (kind != "pad" && kind != "remote") {
    std::fputs("Usage: virtual_input pad|remote < script\n", stderr);
    return 2;
  }
  const bool isPad = kind == "pad";
  const auto& keys = isPad ? kPadKeys : kRemoteKeys;

  libevdev* device = libevdev_new();
  libevdev_set_name(device, isPad ? "Microsoft X-Box 360 pad" : "Couch Test Remote");
  libevdev_set_id_bustype(device, isPad ? BUS_USB : BUS_BLUETOOTH);
  libevdev_set_id_vendor(device, isPad ? 0x045e : 0x0001);
  libevdev_set_id_product(device, isPad ? 0x028e : 0x0001);
  libevdev_set_id_version(device, 0x0110);
  libevdev_enable_event_type(device, EV_KEY);
  for (const auto& [name, code] : keys) libevdev_enable_event_code(device, EV_KEY, code, nullptr);
  if (isPad) {
    libevdev_enable_event_type(device, EV_ABS);
    for (unsigned code : {ABS_X, ABS_Y, ABS_RX, ABS_RY}) axis(device, code, -32768, 32767);
    for (unsigned code : {ABS_Z, ABS_RZ}) axis(device, code, 0, 255);
    for (unsigned code : {ABS_HAT0X, ABS_HAT0Y}) axis(device, code, -1, 1);
  }
  libevdev_uinput* output = nullptr;
  if (libevdev_uinput_create_from_device(device, LIBEVDEV_UINPUT_OPEN_MANAGED, &output) != 0) {
    std::perror("uinput");
    return 1;
  }
  std::printf("%s\n", libevdev_uinput_get_devnode(output));
  std::fflush(stdout);
  sleepMs(1200);  // For udev and the daemon to take it in.

  const auto send = [output](unsigned type, unsigned code, int value) {
    libevdev_uinput_write_event(output, type, code, value);
    libevdev_uinput_write_event(output, EV_SYN, SYN_REPORT, 0);
  };
  const std::map<std::string, std::pair<unsigned, int>> hat = {
      {"up", {ABS_HAT0Y, -1}}, {"down", {ABS_HAT0Y, 1}}, {"left", {ABS_HAT0X, -1}}, {"right", {ABS_HAT0X, 1}}};
  const auto press = [&](const std::string& name, bool isDown) {
    if (const auto key = keys.find(name); key != keys.end()) send(EV_KEY, key->second, isDown);
    else if (const auto way = hat.find(name); isPad && way != hat.end())
      send(EV_ABS, way->second.first, isDown ? way->second.second : 0);
    else std::fprintf(stderr, "no key %s\n", name.c_str());
  };

  std::string step;
  while (std::getline(std::cin, step, ';')) {
    std::istringstream words(step);
    std::string verb, name;
    words >> verb;
    if (verb == "wait") {
      int ms = 0;
      words >> ms;
      sleepMs(ms);
    } else if (verb == "stick") {
      double x = 0, y = 0;
      words >> x >> y;
      send(EV_ABS, ABS_X, static_cast<int>(x * 32767));
      send(EV_ABS, ABS_Y, static_cast<int>(y * 32767));
    } else if (words >> name) {
      if (verb != "up") press(name, true);
      if (verb == "tap") sleepMs(40);
      if (verb != "down") press(name, false);
      sleepMs(40);
    }
  }
  libevdev_uinput_destroy(output);
  libevdev_free(device);
}
