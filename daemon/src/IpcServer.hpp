#pragma once

#include <poll.h>

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace couch {

std::string socketPath();

// Newline-framed messages over a Unix socket only this user can open. Never
// blocks: a client that stops reading is dropped rather than waited for.
class IpcServer {
 public:
  using LineHandler = std::function<void(int client, std::string_view line)>;
  using CloseHandler = std::function<void(int client)>;

  IpcServer() = default;
  ~IpcServer();
  IpcServer(const IpcServer&) = delete;
  IpcServer& operator=(const IpcServer&) = delete;

  // Throws std::runtime_error, also when another daemon already answers there.
  void listen(const std::string& path);
  void onLine(LineHandler handler) { lineHandler_ = std::move(handler); }
  void onClose(CloseHandler handler) { closeHandler_ = std::move(handler); }

  void addPollFds(std::vector<pollfd>& fds) const;
  void handle(const pollfd& fd);

  void send(int client, const std::string& message);
  void broadcast(const std::string& message);
  size_t clientCount() const { return clients_.size(); }

 private:
  struct Client {
    std::string in;
    std::string out;
    bool isDoomed = false;
  };

  void accept();
  void read(int fd);
  void flush(int fd);
  void drop(int fd);

  int listener_ = -1;
  std::string path_;
  std::map<int, Client> clients_;
  LineHandler lineHandler_;
  CloseHandler closeHandler_;
};

}  // namespace couch
