#pragma once

#include <cstdio>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

// key=value lines on stderr, with the <N> prefix journald reads as a priority.
// Never pass device addresses, device names or typed text: the journal outlives
// the session, and OSK text can be a password.
namespace couch::log {

using Fields = std::initializer_list<std::pair<std::string_view, std::string>>;

inline void write(int priority, std::string_view event, Fields fields) {
  std::string line = "<" + std::to_string(priority) + ">event=" + std::string(event);
  for (const auto& [key, value] : fields) {
    line += ' ';
    line += key;
    line += "=\"";
    for (char c : value) line += (c == '"' || c == '\n') ? ' ' : c;
    line += '"';
  }
  line += '\n';
  std::fputs(line.c_str(), stderr);
}

inline void info(std::string_view event, Fields fields = {}) { write(6, event, fields); }
inline void warning(std::string_view event, Fields fields = {}) { write(4, event, fields); }
inline void error(std::string_view event, Fields fields = {}) { write(3, event, fields); }

}  // namespace couch::log
