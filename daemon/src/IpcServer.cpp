#include "IpcServer.hpp"

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

#include "Log.hpp"
#include "Protocol.hpp"

namespace couch {
namespace {

constexpr size_t kMaxClients = 16;
constexpr size_t kMaxQueuedBytes = 256 * 1024;

sockaddr_un addressFor(const std::string& path) {
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  if (path.empty() || path.size() >= sizeof address.sun_path)
    throw std::runtime_error("socket path is empty or too long");
  std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
  return address;
}

bool isAnswering(const sockaddr_un& address) {
  const int probe = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (probe < 0) return false;
  const bool isConnected = ::connect(probe, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0;
  ::close(probe);
  return isConnected;
}

}  // namespace

std::string socketPath() {
  const char* runtime = std::getenv("XDG_RUNTIME_DIR");
  if (!runtime || !*runtime) return "";
  return std::string(runtime) + "/omarchy-couchd.sock";
}

IpcServer::~IpcServer() {
  for (const auto& [fd, client] : clients_) ::close(fd);
  if (listener_ >= 0) {
    ::close(listener_);
    ::unlink(path_.c_str());
  }
}

void IpcServer::listen(const std::string& path) {
  const sockaddr_un address = addressFor(path);
  if (isAnswering(address)) throw std::runtime_error("another omarchy-couchd is already running");

  struct stat existing {};
  if (::lstat(path.c_str(), &existing) == 0) {
    if (!S_ISSOCK(existing.st_mode)) throw std::runtime_error("socket path is taken by something else");
    ::unlink(path.c_str());
  }

  const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  if (fd < 0) throw std::runtime_error("cannot create socket");
  // The umask covers the moment between bind and chmod.
  const mode_t previous = ::umask(077);
  const int bound = ::bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address);
  ::umask(previous);
  if (bound != 0 || ::chmod(path.c_str(), 0600) != 0 || ::listen(fd, 8) != 0) {
    const std::string reason = std::strerror(errno);
    ::close(fd);
    throw std::runtime_error("cannot listen on socket: " + reason);
  }
  listener_ = fd;
  path_ = path;
}

void IpcServer::addPollFds(std::vector<pollfd>& fds) const {
  if (listener_ >= 0) fds.push_back({listener_, POLLIN, 0});
  for (const auto& [fd, client] : clients_)
    fds.push_back({fd, static_cast<short>(client.out.empty() ? POLLIN : POLLIN | POLLOUT), 0});
}

void IpcServer::handle(const pollfd& fd) {
  if (!fd.revents) return;
  if (fd.fd == listener_) {
    accept();
    return;
  }
  const auto found = clients_.find(fd.fd);
  if (found == clients_.end()) return;
  if (found->second.isDoomed) {
    drop(fd.fd);
    return;
  }
  if (fd.revents & POLLOUT) flush(fd.fd);
  if (clients_.count(fd.fd) && (fd.revents & (POLLIN | POLLHUP | POLLERR))) read(fd.fd);
}

void IpcServer::accept() {
  const int fd = ::accept4(listener_, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
  if (fd < 0) return;
  ucred peer{};
  socklen_t length = sizeof peer;
  const bool isOwn = ::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &length) == 0 && peer.uid == ::getuid();
  if (!isOwn || clients_.size() >= kMaxClients) {
    log::warning("client_refused", {{"reason", isOwn ? "too_many" : "other_user"}});
    ::close(fd);
    return;
  }
  clients_.emplace(fd, Client{});
}

void IpcServer::read(int fd) {
  char buffer[4096];
  const ssize_t count = ::recv(fd, buffer, sizeof buffer, 0);
  if (count < 0 && (errno == EAGAIN || errno == EINTR)) return;
  if (count <= 0) {
    drop(fd);
    return;
  }
  clients_[fd].in.append(buffer, static_cast<size_t>(count));

  while (true) {
    // A handler can send, and a failed send can doom the client.
    const auto found = clients_.find(fd);
    if (found == clients_.end() || found->second.isDoomed) return;
    std::string& in = found->second.in;
    const size_t end = in.find('\n');
    if (end == std::string::npos ? in.size() > kMaxLineBytes : end > kMaxLineBytes) {
      send(fd, errorEvent({"line_too_long", "Messages are limited to 8192 bytes"}));
      drop(fd);
      return;
    }
    if (end == std::string::npos) return;
    const std::string line = in.substr(0, end);
    in.erase(0, end + 1);
    if (!line.empty() && lineHandler_) lineHandler_(fd, line);
  }
}

void IpcServer::send(int client, const std::string& message) {
  const auto found = clients_.find(client);
  if (found == clients_.end() || found->second.isDoomed) return;
  if (found->second.out.size() + message.size() > kMaxQueuedBytes) {
    log::warning("client_dropped", {{"reason", "not_reading"}});
    found->second.isDoomed = true;
    ::shutdown(client, SHUT_RDWR);  // Wakes poll, which then drops it.
    return;
  }
  found->second.out += message;
  flush(client);
}

void IpcServer::broadcast(const std::string& message) {
  for (const auto& [fd, client] : clients_) send(fd, message);
}

void IpcServer::flush(int fd) {
  Client& client = clients_[fd];
  while (!client.out.empty()) {
    const ssize_t count = ::send(fd, client.out.data(), client.out.size(), MSG_NOSIGNAL);
    if (count < 0) {
      if (errno == EINTR) continue;
      if (errno != EAGAIN) {
        client.isDoomed = true;
        ::shutdown(fd, SHUT_RDWR);
      }
      return;
    }
    client.out.erase(0, static_cast<size_t>(count));
  }
}

void IpcServer::drop(int fd) {
  if (!clients_.erase(fd)) return;
  ::close(fd);
  if (closeHandler_) closeHandler_(fd);
}

}  // namespace couch
