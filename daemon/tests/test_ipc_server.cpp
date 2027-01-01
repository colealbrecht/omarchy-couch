#include <gtest/gtest.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>

#include "IpcServer.hpp"

using couch::IpcServer;

namespace {

class IpcServerTest : public ::testing::Test {
 protected:
  void SetUp() override {
    char directory[] = "/tmp/couchd-test-XXXXXX";
    ASSERT_NE(::mkdtemp(directory), nullptr);
    directory_ = directory;
    path = directory_ + "/sock";
    server.onLine([this](int client, std::string_view line) {
      lines.emplace_back(line);
      server.send(client, "got it\n");
    });
    server.onClose([this](int) { ++closed; });
    server.listen(path);
  }
  void TearDown() override {
    for (int fd : clients) ::close(fd);
    ::unlink(path.c_str());
    ::rmdir(directory_.c_str());
  }

  int connect() {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::strcpy(address.sun_path, path.c_str());
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    EXPECT_EQ(::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof address), 0);
    clients.push_back(fd);
    pump();
    return fd;
  }
  void write(int fd, const std::string& text) {
    ASSERT_EQ(::send(fd, text.data(), text.size(), MSG_NOSIGNAL), static_cast<ssize_t>(text.size()));
    pump();
  }
  void pump() {
    for (int i = 0; i < 20; ++i) {
      std::vector<pollfd> fds;
      server.addPollFds(fds);
      if (::poll(fds.data(), fds.size(), 5) <= 0) return;
      for (const pollfd& fd : fds) server.handle(fd);
    }
  }

  IpcServer server;
  std::string path;
  std::vector<std::string> lines;
  std::vector<int> clients;
  int closed = 0;

 private:
  std::string directory_;
};

}  // namespace

TEST_F(IpcServerTest, Listen_Socket_IsPrivate) {
  struct stat info {};
  ASSERT_EQ(::stat(path.c_str(), &info), 0);
  EXPECT_EQ(info.st_mode & 0777, 0600u);
}

TEST_F(IpcServerTest, Read_SplitAndJoinedLines_AreFramed) {
  const int client = connect();
  write(client, "one\ntw");
  EXPECT_EQ(lines, std::vector<std::string>{"one"});
  write(client, "o\nthree\n");
  EXPECT_EQ(lines, (std::vector<std::string>{"one", "two", "three"}));
}

TEST_F(IpcServerTest, Read_OversizedLine_DropsTheClient) {
  const int client = connect();
  write(client, std::string(9000, 'x'));
  EXPECT_EQ(server.clientCount(), 0u);
  EXPECT_EQ(closed, 1);
  EXPECT_TRUE(lines.empty());
}

TEST_F(IpcServerTest, Broadcast_ClientThatNeverReads_IsDropped) {
  connect();
  const std::string chunk(64 * 1024, 'x');
  for (int i = 0; i < 40; ++i) server.broadcast(chunk);
  pump();
  EXPECT_EQ(server.clientCount(), 0u);
}

TEST_F(IpcServerTest, Listen_SecondServer_IsRefused) {
  IpcServer second;
  EXPECT_THROW(second.listen(path), std::runtime_error);
}
