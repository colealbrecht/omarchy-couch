#pragma once

#include <map>
#include <string>

#include "ActionRouter.hpp"
#include "PointerController.hpp"
#include "Types.hpp"

namespace couch {

// The daemon's share of ~/.config/omarchy-couch/config.json. The plugin owns
// the file and is its only writer; the daemon reads it and ignores the rest.
struct Config {
  RouterConfig router;
  PointerConfig pointer;
  bool isRumbleEnabled = true;
  std::map<std::string, Role> roles;

  Role roleFor(const std::string& deviceId) const;
};

// Out-of-range numbers are clamped and wrong types fall back to the default,
// so a typo in one setting can't take the controllers away. Returns false,
// leaving config at its defaults, only when the text isn't a JSON object.
bool parseConfig(const std::string& text, Config& config);

std::string configPath();
Config loadConfig(const std::string& path);

}  // namespace couch
