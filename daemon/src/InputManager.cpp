#include "InputManager.hpp"

#include <fcntl.h>
#include <libevdev/libevdev.h>
#include <libudev.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "Log.hpp"

namespace couch {
namespace {

// A device's nodes arrive one by one. Judge it once they are all there, or a
// keyboard's media keys would pass for a remote before its letters show up.
constexpr int64_t kSettleMs = 300;
constexpr int64_t kPumpMs = 50;
constexpr int64_t kPumpForMs = 1500;
// SDL holds a quick Guide release back until 250 ms after the press, and only
// lets it out when asked again. Asking once per event would lose the tap.
constexpr int64_t kPumpAfterInputMs = 350;
constexpr int64_t kUnwatchedPadMs = 16;

// Steam Input's stand-in for a pad that is also connected for real. Following
// both would count every press twice.
constexpr uint16_t kValveVendor = 0x28de;
constexpr uint16_t kSteamVirtualPad = 0x11ff;

std::string attribute(udev_device* device, const char* name) {
  const char* value = device ? udev_device_get_sysattr_value(device, name) : nullptr;
  return value ? value : "";
}

uint16_t hexAttribute(udev_device* device, const char* name) {
  return static_cast<uint16_t>(std::strtoul(attribute(device, name).c_str(), nullptr, 16));
}

std::string idForNode(udev* context, const std::string& path) {
  udev_device* node =
      udev_device_new_from_subsystem_sysname(context, "input", std::filesystem::path(path).filename().c_str());
  if (!node) return "";
  udev_device* parent = udev_device_get_parent_with_subsystem_devtype(node, "input", nullptr);
  const std::string id = deviceIdFor(hexAttribute(parent, "id/bustype"), hexAttribute(parent, "id/vendor"),
                                     hexAttribute(parent, "id/product"), attribute(parent, "uniq"));
  udev_device_unref(node);
  return id;
}

// The kernel's pad drivers publish the battery beside the input device.
std::optional<int> batteryForNode(const std::string& path) {
  std::error_code ignored;
  const auto supplies = std::filesystem::path("/sys/class/input") / std::filesystem::path(path).filename() /
                        "device/device/power_supply";
  for (const auto& supply : std::filesystem::directory_iterator(supplies, ignored)) {
    std::ifstream file(supply.path() / "capacity");
    int percent = 0;
    if (file >> percent && percent >= 0 && percent <= 100) return percent;
  }
  return std::nullopt;
}

const char* familyOf(SDL_GameController* controller) {
  switch (SDL_GameControllerGetType(controller)) {
    case SDL_CONTROLLER_TYPE_XBOX360:
    case SDL_CONTROLLER_TYPE_XBOXONE: return "xbox";
    case SDL_CONTROLLER_TYPE_PS3:
    case SDL_CONTROLLER_TYPE_PS4:
    case SDL_CONTROLLER_TYPE_PS5: return "playstation";
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return "nintendo";
    default: return "generic";
  }
}

std::optional<Control> controlFor(uint8_t button) {
  switch (button) {
    case SDL_CONTROLLER_BUTTON_A: return Control::A;
    case SDL_CONTROLLER_BUTTON_B: return Control::B;
    case SDL_CONTROLLER_BUTTON_X: return Control::X;
    case SDL_CONTROLLER_BUTTON_Y: return Control::Y;
    case SDL_CONTROLLER_BUTTON_BACK: return Control::Back;
    case SDL_CONTROLLER_BUTTON_GUIDE: return Control::Guide;
    case SDL_CONTROLLER_BUTTON_START: return Control::Start;
    case SDL_CONTROLLER_BUTTON_LEFTSTICK: return Control::LeftStick;
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return Control::RightStick;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return Control::LeftShoulder;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return Control::RightShoulder;
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return Control::Up;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return Control::Down;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return Control::Left;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return Control::Right;
    default: return std::nullopt;
  }
}

}  // namespace

std::vector<SurveyedDevice> surveyDevices(udev* context, const Config& config) {
  std::map<std::string, std::vector<NodeTraits>> byId;
  udev_enumerate* enumerate = udev_enumerate_new(context);
  udev_enumerate_add_match_subsystem(enumerate, "input");
  udev_enumerate_add_match_sysname(enumerate, "event*");
  udev_enumerate_scan_devices(enumerate);
  udev_list_entry* entry = nullptr;
  udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(enumerate)) {
    udev_device* node = udev_device_new_from_syspath(context, udev_list_entry_get_name(entry));
    if (!node) continue;
    udev_device* parent = udev_device_get_parent_with_subsystem_devtype(node, "input", nullptr);
    if (const char* path = udev_device_get_devnode(node); path && parent) {
      NodeTraits traits;
      traits.path = path;
      traits.name = attribute(parent, "name");
      traits.bus = hexAttribute(parent, "id/bustype");
      traits.id = deviceIdFor(traits.bus, hexAttribute(parent, "id/vendor"), hexAttribute(parent, "id/product"),
                              attribute(parent, "uniq"));
      traits.keyBits = parseCapabilities(attribute(parent, "capabilities/key"));
      const char* joystick = udev_device_get_property_value(node, "ID_INPUT_JOYSTICK");
      traits.isJoystick = (joystick && std::strcmp(joystick, "1") == 0) || traits.hasKey(BTN_GAMEPAD);
      byId[traits.id].push_back(std::move(traits));
    }
    udev_device_unref(node);
  }
  udev_enumerate_unref(enumerate);

  std::vector<SurveyedDevice> devices;
  for (auto& [id, nodes] : byId) {
    const Verdict verdict = classify(nodes, config.roleFor(id));
    devices.push_back({id, std::move(nodes), verdict});
  }
  return devices;
}

std::unique_ptr<InputManager::RemoteNode> InputManager::RemoteNode::open(const std::string& path, int& error) {
  std::unique_ptr<RemoteNode> node(new RemoteNode);
  node->fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (node->fd < 0) {
    error = errno;
    return nullptr;
  }
  if (const int result = libevdev_new_from_fd(node->fd, &node->device); result < 0) {
    node->device = nullptr;
    error = -result;
    return nullptr;
  }
  return node;
}

InputManager::RemoteNode::~RemoteNode() {
  if (isGrabbed) setGrabbed(false);
  if (device) libevdev_free(device);
  if (fd >= 0) ::close(fd);
}

bool InputManager::RemoteNode::setGrabbed(bool isWanted) {
  if (libevdev_grab(device, isWanted ? LIBEVDEV_GRAB : LIBEVDEV_UNGRAB) != 0) return false;
  isGrabbed = isWanted;
  return true;
}

bool InputManager::RemoteNode::hasKeyDown() const {
  for (unsigned code = 1; code < KEY_MAX; ++code)
    if (libevdev_get_event_value(device, EV_KEY, code)) return true;
  return false;
}

InputManager::InputManager(InputCallbacks callbacks) : callbacks_(std::move(callbacks)) {}

InputManager::~InputManager() {
  remoteNodes_.clear();
  for (auto& [instance, pad] : pads_) {
    if (pad.wakeFd >= 0) ::close(pad.wakeFd);
    SDL_GameControllerClose(pad.controller);
  }
  if (isSdlReady_) SDL_Quit();
  if (monitor_) udev_monitor_unref(monitor_);
  if (udev_) udev_unref(udev_);
}

void InputManager::start(const Config& config, int64_t nowMs) {
  config_ = config;
  udev_ = udev_new();
  monitor_ = udev_ ? udev_monitor_new_from_netlink(udev_, "udev") : nullptr;
  if (monitor_) {
    udev_monitor_filter_add_match_subsystem_devtype(monitor_, "input", nullptr);
    udev_monitor_enable_receiving(monitor_);
  } else {
    setError("udev_unavailable", "Cannot watch for devices being connected");
  }

  SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  // SDL's own HID drivers reconfigure a pad as they open it, under the feet of
  // the game using it. The kernel's event nodes can be shared, and polled.
  SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");
  isSdlReady_ = SDL_Init(SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK | SDL_INIT_EVENTS) == 0;
  if (!isSdlReady_) setError("sdl_init_failed", "Game controllers are unavailable");

  if (udev_) scanRemotes();
  pumpSdl();
  // SDL finds pads on a thread of its own, so ask a few more times.
  pumpUntilMs_ = nowMs + kPumpForMs;
  pumpDueMs_ = nowMs + kPumpMs;
}

void InputManager::setConfig(const Config& config, int64_t nowMs) {
  config_ = config;
  scanDueMs_ = nowMs;
  std::vector<SDL_JoystickID> ignored;
  for (const auto& [instance, pad] : pads_)
    if (config_.roleFor(pad.info.id) == Role::Ignore) ignored.push_back(instance);
  for (SDL_JoystickID instance : ignored) closePad(instance);
  if (isSdlReady_)
    for (int index = 0; index < SDL_NumJoysticks(); ++index) openPad(index);
}

void InputManager::setError(const std::string& code, std::optional<std::string> message) {
  const auto found = errors_.find(code);
  if (message ? (found != errors_.end() && found->second == *message) : found == errors_.end()) return;
  if (message) {
    errors_[code] = *message;
    log::error(code, {{"message", *message}});
  } else {
    errors_.erase(found);
  }
  if (callbacks_.errorsChanged) callbacks_.errorsChanged();
}

std::vector<ErrorInfo> InputManager::errors() const {
  std::vector<ErrorInfo> list;
  for (const auto& [code, message] : errors_) list.push_back({code, message});
  return list;
}

// ------------------------------------------------------------------ polling

void InputManager::addPollFds(std::vector<pollfd>& fds) const {
  if (monitor_) fds.push_back({udev_monitor_get_fd(monitor_), POLLIN, 0});
  for (const auto& [instance, pad] : pads_)
    if (pad.wakeFd >= 0) fds.push_back({pad.wakeFd, POLLIN, 0});
  for (const auto& [path, node] : remoteNodes_) fds.push_back({node->fd, POLLIN, 0});
}

void InputManager::handle(const pollfd& fd, int64_t nowMs) {
  if (!fd.revents) return;
  if (monitor_ && fd.fd == udev_monitor_get_fd(monitor_)) {
    while (udev_device* device = udev_monitor_receive_device(monitor_)) udev_device_unref(device);
    scanDueMs_ = nowMs + kSettleMs;
    pumpUntilMs_ = nowMs + kPumpForMs;
    pumpDueMs_ = nowMs;
    return;
  }
  for (auto& [instance, pad] : pads_) {
    if (pad.wakeFd != fd.fd) continue;
    // SDL reads the events from its own descriptor; ours only wakes us.
    char discard[1024];
    ssize_t count = 0;
    while ((count = ::read(pad.wakeFd, discard, sizeof discard)) > 0) {
    }
    if (count < 0 && errno != EAGAIN) {  // Unplugged; SDL reports it in a moment.
      ::close(pad.wakeFd);
      pad.wakeFd = -1;
    }
    pumpSdl();
    pumpUntilMs_ = std::max(pumpUntilMs_, nowMs + kPumpAfterInputMs);
    if (!pumpDueMs_) pumpDueMs_ = nowMs + kPumpMs;
    return;
  }
  for (const auto& [path, node] : remoteNodes_) {
    if (node->fd != fd.fd) continue;
    readRemote(std::string(path), nowMs);
    return;
  }
}

void InputManager::onTimer(int64_t nowMs) {
  if (scanDueMs_ && nowMs >= *scanDueMs_) {
    scanDueMs_.reset();
    if (udev_) scanRemotes();
  }
  if (pumpDueMs_ && nowMs >= *pumpDueMs_) {
    pumpSdl();
    const bool hasUnwatched =
        std::any_of(pads_.begin(), pads_.end(), [](const auto& entry) { return entry.second.wakeFd < 0; });
    if (hasUnwatched) pumpDueMs_ = nowMs + kUnwatchedPadMs;
    else if (nowMs < pumpUntilMs_) pumpDueMs_ = nowMs + kPumpMs;
    else pumpDueMs_.reset();
  }
}

std::optional<int64_t> InputManager::nextDeadline() const {
  if (scanDueMs_ && pumpDueMs_) return std::min(*scanDueMs_, *pumpDueMs_);
  return scanDueMs_ ? scanDueMs_ : pumpDueMs_;
}

// --------------------------------------------------------------------- pads

void InputManager::pumpSdl() {
  if (!isSdlReady_) return;
  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    switch (event.type) {
      case SDL_CONTROLLERDEVICEADDED: openPad(event.cdevice.which); break;
      case SDL_CONTROLLERDEVICEREMOVED: closePad(event.cdevice.which); break;
      case SDL_CONTROLLERBUTTONDOWN:
      case SDL_CONTROLLERBUTTONUP: {
        const auto pad = pads_.find(event.cbutton.which);
        const auto control = controlFor(event.cbutton.button);
        if (pad != pads_.end() && control)
          callbacks_.control(pad->second.info.id, DeviceKind::Gamepad, *control,
                             event.type == SDL_CONTROLLERBUTTONDOWN);
        break;
      }
      case SDL_CONTROLLERAXISMOTION: {
        const auto pad = pads_.find(event.caxis.which);
        if (pad != pads_.end()) onAxis(pad->second, event.caxis.axis, event.caxis.value);
        break;
      }
      default: break;
    }
  }
}

void InputManager::openPad(int index) {
  if (!SDL_IsGameController(index)) return;
  if (pads_.count(SDL_JoystickGetDeviceInstanceID(index))) return;
  const uint16_t vendor = SDL_JoystickGetDeviceVendor(index);
  const uint16_t product = SDL_JoystickGetDeviceProduct(index);
  if (vendor == kValveVendor && product == kSteamVirtualPad) return;

  const char* path = SDL_GameControllerPathForIndex(index);
  Pad pad;
  pad.node = path ? path : "";
  const bool isEventNode = pad.node.rfind("/dev/input/event", 0) == 0;
  std::string id = isEventNode && udev_ ? idForNode(udev_, pad.node) : "";
  if (id.empty()) id = deviceIdFor(0, vendor, product, "");
  if (config_.roleFor(id) == Role::Ignore) return;
  // Two of the same USB pad have nothing else to tell them apart.
  const auto isTaken = [this](const std::string& candidate) {
    return std::any_of(pads_.begin(), pads_.end(),
                       [&candidate](const auto& entry) { return entry.second.info.id == candidate; });
  };
  const std::string base = id;
  for (int n = 2; isTaken(id); ++n) id = base + "#" + std::to_string(n);

  pad.controller = SDL_GameControllerOpen(index);
  if (!pad.controller) {
    log::warning("gamepad_open_failed", {{"reason", SDL_GetError()}});
    return;
  }
  if (isEventNode) pad.wakeFd = ::open(pad.node.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  const char* name = SDL_GameControllerName(pad.controller);
  pad.info = {id, DeviceKind::Gamepad, name ? name : "", familyOf(pad.controller),
              isEventNode ? batteryForNode(pad.node) : std::nullopt};
  if (pad.wakeFd < 0) pumpDueMs_ = 0;

  const SDL_JoystickID instance = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad.controller));
  const DeviceInfo info = pad.info;
  pads_[instance] = std::move(pad);
  log::info("gamepad_added", {{"family", info.family}});
  callbacks_.deviceAdded(info);
}

void InputManager::closePad(SDL_JoystickID instance) {
  const auto found = pads_.find(instance);
  if (found == pads_.end()) return;
  const std::string id = found->second.info.id;
  if (found->second.wakeFd >= 0) ::close(found->second.wakeFd);
  SDL_GameControllerClose(found->second.controller);
  pads_.erase(found);
  log::info("gamepad_removed");
  callbacks_.deviceRemoved(id);
}

void InputManager::onAxis(Pad& pad, uint8_t axis, int value) {
  const double position = std::clamp(value / 32767.0, -1.0, 1.0);
  const auto trigger = [&](bool& isDown, Control control) {
    const bool isPressed = position > (isDown ? 0.3 : 0.5);
    if (isPressed == isDown) return;
    isDown = isPressed;
    callbacks_.control(pad.info.id, DeviceKind::Gamepad, control, isDown);
  };
  switch (axis) {
    case SDL_CONTROLLER_AXIS_LEFTX:
    case SDL_CONTROLLER_AXIS_LEFTY:
      (axis == SDL_CONTROLLER_AXIS_LEFTX ? pad.leftX : pad.leftY) = position;
      callbacks_.leftStick(pad.info.id, pad.leftX, pad.leftY);
      break;
    case SDL_CONTROLLER_AXIS_RIGHTX: pad.rightX = position; break;
    case SDL_CONTROLLER_AXIS_RIGHTY: pad.rightY = position; break;
    case SDL_CONTROLLER_AXIS_TRIGGERLEFT: trigger(pad.isLeftTriggerDown, Control::LeftTrigger); break;
    case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: trigger(pad.isRightTriggerDown, Control::RightTrigger); break;
    default: break;
  }
}

void InputManager::fillPointerInput(PointerInput& input) const {
  // The stick pushed furthest wins, so a second pad lying idle changes nothing.
  const auto pick = [](double& x, double& y, double candidateX, double candidateY) {
    if (std::hypot(candidateX, candidateY) <= std::hypot(x, y)) return;
    x = candidateX;
    y = candidateY;
  };
  for (const auto& [instance, pad] : pads_) {
    pick(input.moveX, input.moveY, pad.leftX, pad.leftY);
    pick(input.scrollX, input.scrollY, pad.rightX, pad.rightY);
  }
}

void InputManager::rumble(const std::string& deviceId, double weak, double strong, int durationMs, int64_t nowMs) {
  if (!config_.isRumbleEnabled) return;
  for (auto& [instance, pad] : pads_) {
    if (deviceId != "*" && deviceId != pad.info.id) continue;
    SDL_GameControllerRumble(pad.controller, static_cast<uint16_t>(strong * 0xffff),
                             static_cast<uint16_t>(weak * 0xffff), static_cast<uint32_t>(durationMs));
  }
  // SDL stops the motors itself, but only when it is next asked for events.
  pumpUntilMs_ = std::max(pumpUntilMs_, nowMs + durationMs + 2 * kPumpMs);
  if (!pumpDueMs_) pumpDueMs_ = nowMs + kPumpMs;
}

// ------------------------------------------------------------------ remotes

void InputManager::scanRemotes() {
  std::map<std::string, std::string> wanted;  // path -> remote id
  std::map<std::string, DeviceInfo> found;
  int denied = 0;
  for (const SurveyedDevice& device : surveyDevices(udev_, config_)) {
    if (!device.verdict.isRemote) continue;
    for (const NodeTraits& node : device.nodes) {
      bool hasMappedKey = false;
      for (unsigned code = 1; code < KEY_MAX && !hasMappedKey; ++code)
        hasMappedKey = node.hasKey(code) && remoteControlFor(code);
      if (!hasMappedKey) continue;
      if (!remoteNodes_.count(node.path)) {
        int error = 0;
        auto opened = RemoteNode::open(node.path, error);
        if (!opened) {
          if (error == EACCES || error == EPERM) ++denied;
          else log::warning("remote_open_failed", {{"reason", std::strerror(error)}});
          continue;
        }
        opened->remoteId = device.id;
        remoteNodes_[node.path] = std::move(opened);
      }
      wanted[node.path] = device.id;
      found.try_emplace(device.id, DeviceInfo{device.id, DeviceKind::Remote, node.name, "remote", std::nullopt});
    }
  }

  std::erase_if(remoteNodes_, [&wanted](const auto& entry) { return !wanted.count(entry.first); });
  std::vector<std::string> gone;
  for (const auto& [id, info] : remotes_)
    if (!found.count(id)) gone.push_back(id);
  for (const std::string& id : gone) {
    remotes_.erase(id);
    log::info("remote_removed");
    callbacks_.deviceRemoved(id);
  }
  for (const auto& [id, info] : found) {
    if (!remotes_.emplace(id, info).second) continue;
    log::info("remote_added");
    callbacks_.deviceAdded(info);
  }
  syncGrabs();
  setError("evdev_permission_denied",
           denied ? std::optional<std::string>(
                        "A Bluetooth remote is connected but may not be read. Install the udev rule: "
                        "packaging/install.sh --udev")
                  : std::nullopt);
}

void InputManager::readRemote(const std::string& path, int64_t nowMs) {
  RemoteNode& node = *remoteNodes_.at(path);
  const std::string id = node.remoteId;
  unsigned flag = LIBEVDEV_READ_FLAG_NORMAL;
  while (true) {
    input_event event{};
    const int status = libevdev_next_event(node.device, flag, &event);
    if (status == LIBEVDEV_READ_STATUS_SYNC) {
      flag = LIBEVDEV_READ_FLAG_SYNC;  // Events were lost; catch up on what is held now.
    } else if (status == -EAGAIN) {
      if (flag == LIBEVDEV_READ_FLAG_NORMAL) break;
      flag = LIBEVDEV_READ_FLAG_NORMAL;
      continue;
    } else if (status < 0) {
      // Gone. Closing it now stops poll() from spinning until the next scan.
      remoteNodes_.erase(path);
      scanDueMs_ = nowMs;
      return;
    }
    if (event.type != EV_KEY) continue;
    const auto control = remoteControlFor(event.code);
    if (!control) continue;
    if (event.value == 2) callbacks_.kernelRepeat(id, *control);
    else callbacks_.control(id, DeviceKind::Remote, *control, event.value == 1);
  }
  syncGrabs();
}

void InputManager::setGrabWanted(bool isWanted) {
  isGrabWanted_ = isWanted;
  syncGrabs();
}

void InputManager::syncGrabs() {
  for (auto& [path, node] : remoteNodes_) {
    if (node->isGrabbed == isGrabWanted_) continue;
    if (isGrabWanted_ && node->hasKeyDown()) continue;  // Retried as the key comes up.
    if (!node->setGrabbed(isGrabWanted_)) log::warning("grab_failed", {{"wanted", isGrabWanted_ ? "1" : "0"}});
  }
}

bool InputManager::isGrabActive() const {
  return std::any_of(remoteNodes_.begin(), remoteNodes_.end(),
                     [](const auto& entry) { return entry.second->isGrabbed; });
}

std::vector<DeviceInfo> InputManager::devices() const {
  std::vector<DeviceInfo> list;
  for (const auto& [instance, pad] : pads_) {
    DeviceInfo info = pad.info;
    if (const auto battery = batteryForNode(pad.node)) info.battery = battery;
    list.push_back(info);
  }
  for (const auto& [id, info] : remotes_) list.push_back(info);
  return list;
}

}  // namespace couch
