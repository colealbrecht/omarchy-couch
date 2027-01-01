#pragma once

#include <SDL.h>
#include <poll.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Config.hpp"
#include "Protocol.hpp"
#include "RemoteClassifier.hpp"

struct libevdev;
struct udev;
struct udev_monitor;

namespace couch {

struct InputCallbacks {
  std::function<void(const DeviceInfo&)> deviceAdded;
  std::function<void(const std::string& id)> deviceRemoved;
  std::function<void(const std::string& id, DeviceKind, Control, bool isDown)> control;
  std::function<void(const std::string& id, Control)> kernelRepeat;
  std::function<void(const std::string& id, double x, double y)> leftStick;
  std::function<void()> errorsChanged;
};

// Every event node on the machine, judged as a device. Needs no permission.
struct SurveyedDevice {
  std::string id;
  std::vector<NodeTraits> nodes;
  Verdict verdict;
};
std::vector<SurveyedDevice> surveyDevices(udev* context, const Config& config);

// Pads through SDL and remotes through libevdev, both hotplugged. Everything
// wakes the caller's poll(), so nothing ticks while nobody touches a button.
class InputManager {
 public:
  explicit InputManager(InputCallbacks callbacks);
  ~InputManager();
  InputManager(const InputManager&) = delete;
  InputManager& operator=(const InputManager&) = delete;

  void start(const Config& config, int64_t nowMs);
  void setConfig(const Config& config, int64_t nowMs);

  // Remotes are grabbed only while this is set, and each only once its keys
  // are up: grabbed mid-press, the desktop would never see the release.
  void setGrabWanted(bool isWanted);
  bool isGrabActive() const;

  void addPollFds(std::vector<pollfd>& fds) const;
  void handle(const pollfd& fd, int64_t nowMs);
  void onTimer(int64_t nowMs);
  std::optional<int64_t> nextDeadline() const;

  std::vector<DeviceInfo> devices() const;
  std::vector<ErrorInfo> errors() const;
  void fillPointerInput(PointerInput& input) const;
  void rumble(const std::string& deviceId, double weak, double strong, int durationMs, int64_t nowMs);

 private:
  struct Pad {
    SDL_GameController* controller = nullptr;
    DeviceInfo info;
    std::string node;
    int wakeFd = -1;
    double leftX = 0, leftY = 0, rightX = 0, rightY = 0;
    bool isLeftTriggerDown = false, isRightTriggerDown = false;
  };
  // One event node of a remote. Closing the descriptor drops its grab, so a
  // crash can't strand one either.
  class RemoteNode {
   public:
    static std::unique_ptr<RemoteNode> open(const std::string& path, int& error);
    ~RemoteNode();
    bool setGrabbed(bool isGrabbed);
    bool hasKeyDown() const;

    int fd = -1;
    libevdev* device = nullptr;
    bool isGrabbed = false;
    std::string remoteId;

   private:
    RemoteNode() = default;
  };

  void pumpSdl();
  void openPad(int index);
  void closePad(SDL_JoystickID instance);
  void onAxis(Pad& pad, uint8_t axis, int value);
  void scanRemotes();
  void readRemote(const std::string& path, int64_t nowMs);
  void syncGrabs();
  void setError(const std::string& code, std::optional<std::string> message);

  InputCallbacks callbacks_;
  Config config_;
  udev* udev_ = nullptr;
  udev_monitor* monitor_ = nullptr;
  bool isSdlReady_ = false;
  bool isGrabWanted_ = false;
  std::map<SDL_JoystickID, Pad> pads_;
  std::map<std::string, std::unique_ptr<RemoteNode>> remoteNodes_;  // by path
  std::map<std::string, DeviceInfo> remotes_;
  std::map<std::string, std::string> errors_;
  std::optional<int64_t> scanDueMs_;
  std::optional<int64_t> pumpDueMs_;
  int64_t pumpUntilMs_ = 0;
};

}  // namespace couch
