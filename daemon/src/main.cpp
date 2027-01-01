#include <libudev.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#include <string_view>
#include <vector>

#include "Config.hpp"
#include "Daemon.hpp"
#include "InputManager.hpp"
#include "Log.hpp"

namespace {

constexpr const char* kUsage = R"(Usage: omarchy-couchd [option]

Turns game controllers and Bluetooth remotes into desktop input, and feeds
them to the Couch OS shell plugin. Runs in the foreground without an option.

  --dry-run          Run without a virtual device or grabs, printing events
  --list-devices     Show input devices, how each is classified, and access
  --ctl <command>    Send a command to the running daemon:
                       get_state | ping | reload_config | set_mode <mode>
  --version
  --help
)";

int listDevices() {
  const couch::Config config = couch::loadConfig(couch::configPath());
  udev* context = udev_new();
  if (!context) {
    std::fputs("udev is unavailable\n", stderr);
    return 1;
  }
  for (const couch::SurveyedDevice& device : couch::surveyDevices(context, config)) {
    bool isGamepad = false;
    for (const couch::NodeTraits& node : device.nodes) isGamepad = isGamepad || node.isJoystick;
    const char* kind = device.verdict.isRemote ? "remote" : isGamepad ? "gamepad" : "-";
    std::printf("%-8s %-24s %s\n", kind, device.id.c_str(), std::string(device.verdict.reason).c_str());
    for (const couch::NodeTraits& node : device.nodes) {
      // Access matters only for what the daemon would open.
      const bool isRelevant = device.verdict.isRemote || node.isJoystick;
      const char* access = ::access(node.path.c_str(), R_OK) == 0 ? "readable" : isRelevant ? "DENIED" : "not readable";
      std::printf("         %-20s %-13s %s\n", node.path.c_str(), access, node.name.c_str());
    }
  }
  udev_unref(context);
  std::printf("\n/dev/uinput: %s\n", ::access("/dev/uinput", W_OK) == 0 ? "writable" : "DENIED");
  return 0;
}

// Sends one command, then a get_state, and prints what comes back: the state
// shows whether the command took, and its arrival that it was handled.
int control(const std::vector<std::string>& arguments) {
  const std::string& name = arguments[0];
  std::string message;
  if (name == "set_mode" && arguments.size() == 2 && couch::modeFromName(arguments[1]))
    message = "{\"cmd\":\"set_mode\",\"mode\":\"" + arguments[1] + "\"}\n";
  else if ((name == "ping" || name == "reload_config") && arguments.size() == 1)
    message = "{\"cmd\":\"" + name + "\"}\n";
  else if (name != "get_state" || arguments.size() != 1) {
    std::fputs(kUsage, stderr);
    return 2;
  }
  message += "{\"cmd\":\"get_state\"}\n";

  const std::string path = couch::socketPath();
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0 || path.empty() || path.size() >= sizeof address.sun_path) return 1;
  std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
  if (::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0) {
    std::fputs("omarchy-couchd is not running (systemctl --user start omarchy-couchd)\n", stderr);
    ::close(fd);
    return 1;
  }
  const bool isSent = ::send(fd, message.data(), message.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(message.size());

  std::string received;
  pollfd waiting{fd, POLLIN, 0};
  char buffer[4096];
  while (isSent && ::poll(&waiting, 1, 2000) > 0) {
    const ssize_t count = ::recv(fd, buffer, sizeof buffer, 0);
    if (count <= 0) break;
    received.append(buffer, static_cast<size_t>(count));
    const size_t state = received.find("\"type\":\"state\"");
    if (state != std::string::npos && received.find('\n', state) != std::string::npos) break;
  }
  ::close(fd);
  std::fputs(received.c_str(), stdout);
  return received.empty() ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  const std::vector<std::string> arguments(argv + 1, argv + argc);
  couch::DaemonOptions options;
  if (!arguments.empty()) {
    const std::string& option = arguments[0];
    if (option == "--help" || option == "-h") {
      std::fputs(kUsage, stdout);
      return 0;
    }
    if (option == "--version") {
      std::puts("omarchy-couchd " COUCHD_VERSION);
      return 0;
    }
    if (option == "--list-devices") return listDevices();
    if (option == "--ctl" && arguments.size() > 1) return control({arguments.begin() + 1, arguments.end()});
    if (option != "--dry-run" || arguments.size() != 1) {
      std::fputs(kUsage, stderr);
      return 2;
    }
    options.isDryRun = true;
  }

  try {
    couch::Daemon(options).run();
    return 0;
  } catch (const std::exception& error) {
    couch::log::error("fatal", {{"message", error.what()}});
    return 1;
  }
}
