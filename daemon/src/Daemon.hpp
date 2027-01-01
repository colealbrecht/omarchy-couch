#pragma once

#include <optional>
#include <string>

#include "ActionRouter.hpp"
#include "Config.hpp"
#include "InputManager.hpp"
#include "IpcServer.hpp"
#include "PointerController.hpp"
#include "UinputEmitter.hpp"

namespace couch {

struct DaemonOptions {
  // Prints what would happen, without a virtual device and without grabs.
  bool isDryRun = false;
};

class Daemon {
 public:
  explicit Daemon(DaemonOptions options);
  // Runs until SIGINT or SIGTERM. Throws if the socket can't be had.
  void run();

 private:
  InputCallbacks inputCallbacks();
  void apply(const ActionRouter::Actions& actions);
  void setMode(Mode mode, const std::string& reason);
  void onLine(int client, std::string_view line);
  void onClientClosed(int client);
  void reloadConfig();
  void publish(const std::string& event);
  void tickPointer(int64_t nowMs);
  std::string state() const;
  std::vector<ErrorInfo> errors() const;
  int pollTimeout(int64_t nowMs) const;
  PointerInput pointerInput() const;

  DaemonOptions options_;
  Config config_;
  ActionRouter router_;
  PointerController pointer_;
  UinputEmitter emitter_;
  InputManager input_;
  IpcServer server_;
  std::optional<ErrorInfo> uinputError_;
  // Whoever put the daemon in a mode that only makes sense with a UI up.
  std::optional<int> uiClient_;
  std::optional<int64_t> pointerTickMs_;
  int64_t nowMs_ = 0;
};

}  // namespace couch
