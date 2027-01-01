#include "Daemon.hpp"

#include <signal.h>
#include <sys/signalfd.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <stdexcept>

#include "Log.hpp"

namespace couch {
namespace {

constexpr int64_t kPointerTickMs = 8;

int64_t steadyMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

bool needsUi(Mode mode) { return mode == Mode::CouchUi || mode == Mode::Osk; }

// SIGINT, SIGTERM and SIGHUP as a descriptor, so that stopping goes through
// the same loop, and the same destructors, as everything else.
class SignalFd {
 public:
  SignalFd() {
    sigemptyset(&mask_);
    for (int signal : {SIGINT, SIGTERM, SIGHUP}) sigaddset(&mask_, signal);
    sigprocmask(SIG_BLOCK, &mask_, nullptr);
    fd_ = ::signalfd(-1, &mask_, SFD_CLOEXEC | SFD_NONBLOCK);
    if (fd_ < 0) throw std::runtime_error("cannot watch for signals");
  }
  ~SignalFd() { ::close(fd_); }
  SignalFd(const SignalFd&) = delete;
  SignalFd& operator=(const SignalFd&) = delete;

  int fd() const { return fd_; }
  int take() const {
    signalfd_siginfo info{};
    return ::read(fd_, &info, sizeof info) == sizeof info ? static_cast<int>(info.ssi_signo) : 0;
  }

 private:
  sigset_t mask_{};
  int fd_ = -1;
};

}  // namespace

Daemon::Daemon(DaemonOptions options) : options_(options), input_(inputCallbacks()) {}

InputCallbacks Daemon::inputCallbacks() {
  InputCallbacks callbacks;
  callbacks.deviceAdded = [this](const DeviceInfo& device) { publish(deviceAddedEvent(device)); };
  callbacks.deviceRemoved = [this](const std::string& id) {
    apply(router_.removeDevice(id));
    publish(deviceRemovedEvent(id));
  };
  callbacks.control = [this](const std::string& id, DeviceKind kind, Control control, bool isDown) {
    apply(router_.onControl(id, kind, control, isDown, nowMs_));
  };
  callbacks.kernelRepeat = [this](const std::string& id, Control control) {
    apply(router_.onKernelRepeat(id, control));
  };
  callbacks.leftStick = [this](const std::string& id, double x, double y) {
    apply(router_.onLeftStick(id, x, y, nowMs_));
  };
  callbacks.errorsChanged = [this] {
    for (const ErrorInfo& error : input_.errors()) publish(errorEvent(error));
    publish(state());
  };
  return callbacks;
}

void Daemon::run() {
  const SignalFd signals;
  server_.onLine([this](int client, std::string_view line) { onLine(client, line); });
  server_.onClose([this](int client) { onClientClosed(client); });
  server_.listen(socketPath());

  if (!options_.isDryRun && !emitter_.open()) {
    uinputError_ = ErrorInfo{"uinput_unavailable", "Cannot create a virtual keyboard and pointer: " + emitter_.error()};
    log::error(uinputError_->code, {{"message", uinputError_->message}});
  }

  nowMs_ = steadyMs();
  config_ = loadConfig(configPath());
  router_.setConfig(config_.router);
  pointer_.setConfig(config_.pointer);
  input_.start(config_, nowMs_);
  log::info("started", {{"version", COUCHD_VERSION}, {"dry_run", options_.isDryRun ? "1" : "0"}});

  std::vector<pollfd> fds;
  while (true) {
    fds.clear();
    fds.push_back({signals.fd(), POLLIN, 0});
    server_.addPollFds(fds);
    const size_t serverEnd = fds.size();
    input_.addPollFds(fds);

    if (::poll(fds.data(), fds.size(), pollTimeout(steadyMs())) < 0 && errno != EINTR)
      throw std::runtime_error("poll failed");
    nowMs_ = steadyMs();

    if (fds[0].revents) {
      if (signals.take() != SIGHUP) break;
      reloadConfig();
    }
    for (size_t i = 1; i < fds.size(); ++i) {
      if (i < serverEnd) server_.handle(fds[i]);
      else input_.handle(fds[i], nowMs_);
    }
    input_.onTimer(nowMs_);
    apply(router_.onTimer(nowMs_));
    emitter_.onTimer(nowMs_);
    tickPointer(nowMs_);
  }

  setMode(Mode::Desktop, "shutdown");
  log::info("stopped");
}

int Daemon::pollTimeout(int64_t nowMs) const {
  std::optional<int64_t> next;
  for (const auto& due : {input_.nextDeadline(), router_.nextDeadline(), emitter_.nextDeadline()})
    if (due) next = next ? std::min(*next, *due) : *due;
  if (router_.mode() == Mode::Pointer && pointer_.isActive(pointerInput())) {
    const int64_t tick = pointerTickMs_ ? *pointerTickMs_ + kPointerTickMs : nowMs;
    next = next ? std::min(*next, tick) : tick;
  }
  return next ? static_cast<int>(std::clamp<int64_t>(*next - nowMs, 0, 60000)) : -1;
}

PointerInput Daemon::pointerInput() const {
  PointerInput input;
  input_.fillPointerInput(input);
  router_.fillPointerInput(input);
  return input;
}

void Daemon::tickPointer(int64_t nowMs) {
  const PointerInput input = pointerInput();
  if (router_.mode() != Mode::Pointer || !pointer_.isActive(input)) {
    if (pointerTickMs_) pointer_.reset();
    pointerTickMs_.reset();
    return;
  }
  if (pointerTickMs_ && nowMs - *pointerTickMs_ < kPointerTickMs) return;
  const int64_t elapsed = pointerTickMs_ ? nowMs - *pointerTickMs_ : kPointerTickMs;
  pointerTickMs_ = nowMs;
  emitter_.move(pointer_.update(input, static_cast<double>(elapsed) / 1000.0));
}

void Daemon::apply(const ActionRouter::Actions& actions) {
  for (const Action& action : actions) {
    switch (action.type) {
      case Action::Type::Input: publish(inputEvent(action.deviceId, action.name, action.isRepeat)); break;
      case Action::Type::KeyTap: emitter_.tap(action.key); break;
      case Action::Type::Mouse: emitter_.mouse(action.button, action.isDown); break;
      case Action::Type::ModeChange: {
        if (!needsUi(action.mode)) uiClient_.reset();
        const bool isGrabbing = action.mode != Mode::Desktop && action.mode != Mode::Passthrough;
        input_.setGrabWanted(isGrabbing && !options_.isDryRun);
        publish(modeChangedEvent(action.mode, action.name));
        break;
      }
    }
  }
}

void Daemon::setMode(Mode mode, const std::string& reason) { apply(router_.setMode(mode, reason)); }

void Daemon::publish(const std::string& event) {
  server_.broadcast(event);
  if (options_.isDryRun) {
    std::fputs(event.c_str(), stdout);
    std::fflush(stdout);
  }
}

std::vector<ErrorInfo> Daemon::errors() const {
  std::vector<ErrorInfo> list = input_.errors();
  if (uinputError_) list.push_back(*uinputError_);
  return list;
}

std::string Daemon::state() const {
  return stateEvent(router_.mode(), input_.devices(), input_.isGrabActive(), errors());
}

void Daemon::reloadConfig() {
  config_ = loadConfig(configPath());
  router_.setConfig(config_.router);
  pointer_.setConfig(config_.pointer);
  input_.setConfig(config_, nowMs_);
}

void Daemon::onClientClosed(int client) {
  if (uiClient_ != client) return;
  // The shell went away with a remote still grabbed for it. Nothing is left to
  // show what the buttons do, so give the remote back to the desktop.
  uiClient_.reset();
  setMode(Mode::Desktop, "ui_disconnected");
}

void Daemon::onLine(int client, std::string_view line) {
  const CommandResult result = parseCommand(line);
  if (!result.command) {
    server_.send(client, errorEvent({result.error, "The command was refused"}));
    return;
  }
  const Command& command = *result.command;
  switch (command.type) {
    case Command::Type::GetState: server_.send(client, state()); break;
    case Command::Type::Ping: server_.send(client, pongEvent()); break;
    case Command::Type::ReloadConfig: reloadConfig(); break;
    case Command::Type::SetMode:
      setMode(command.mode, "client");
      if (needsUi(command.mode)) uiClient_ = client;
      break;
    case Command::Type::Rumble:
      input_.rumble(command.deviceId, command.weak, command.strong, command.durationMs, nowMs_);
      break;
    case Command::Type::ClassifyDevice:
      config_.roles[command.deviceId] = command.role;
      input_.setConfig(config_, nowMs_);
      break;
    case Command::Type::EmitKey:
    case Command::Type::EmitText:
      if (!emitter_.isOpen()) {
        server_.send(client, errorEvent(uinputError_.value_or(ErrorInfo{"uinput_unavailable", "Dry run"})));
        break;
      }
      if (command.type == Command::Type::EmitKey) emitter_.queue({command.keyCode, false});
      else
        for (char c : command.text) emitter_.queue(*strokeFor(c));
      break;
  }
}

}  // namespace couch
