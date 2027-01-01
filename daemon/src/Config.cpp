#include "Config.hpp"

#include <json-c/json.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>

#include "Log.hpp"

namespace couch {
namespace {

struct JsonDeleter {
  void operator()(json_object* object) const { json_object_put(object); }
};
using JsonPtr = std::unique_ptr<json_object, JsonDeleter>;

json_object* member(json_object* object, const char* key, json_type type) {
  json_object* value = nullptr;
  if (!object || !json_object_object_get_ex(object, key, &value)) return nullptr;
  return json_object_is_type(value, type) ? value : nullptr;
}

double number(json_object* object, const char* key, double fallback, double low, double high) {
  json_object* value = member(object, key, json_type_double);
  if (!value) value = member(object, key, json_type_int);
  if (!value) return fallback;
  const double parsed = json_object_get_double(value);
  return std::isfinite(parsed) ? std::clamp(parsed, low, high) : fallback;
}

int64_t milliseconds(json_object* object, const char* key, int64_t fallback, int64_t low, int64_t high) {
  return std::llround(number(object, key, static_cast<double>(fallback), static_cast<double>(low),
                             static_cast<double>(high)));
}

}  // namespace

Role Config::roleFor(const std::string& deviceId) const {
  const auto found = roles.find(deviceId);
  return found == roles.end() ? Role::Auto : found->second;
}

bool parseConfig(const std::string& text, Config& config) {
  config = Config{};
  const JsonPtr root(json_tokener_parse(text.c_str()));
  if (!root || !json_object_is_type(root.get(), json_type_object)) return false;

  if (json_object* input = member(root.get(), "input", json_type_object)) {
    PointerConfig& pointer = config.pointer;
    pointer.deadzone = number(input, "deadzone", pointer.deadzone, 0.02, 0.6);
    pointer.speed = number(input, "pointerSpeed", pointer.speed, 100, 6000);
    pointer.scrollSpeed = number(input, "scrollSpeed", pointer.scrollSpeed, 1, 60);
    RouterConfig& router = config.router;
    router.guideHoldMs = milliseconds(input, "guideHoldMs", router.guideHoldMs, 200, 3000);
    router.passthroughHoldMs = milliseconds(input, "passthroughHoldMs", router.passthroughHoldMs, 500, 5000);
    router.navRepeatDelayMs = milliseconds(input, "navRepeatDelayMs", router.navRepeatDelayMs, 150, 2000);
    router.navRepeatIntervalMs =
        milliseconds(input, "navRepeatIntervalMs", router.navRepeatIntervalMs, 30, 1000);
    if (json_object* rumble = member(input, "rumble", json_type_boolean))
      config.isRumbleEnabled = json_object_get_boolean(rumble);
  }

  if (json_object* devices = member(root.get(), "devices", json_type_object)) {
    json_object_object_foreach(devices, id, device) {
      json_object* role = member(device, "role", json_type_string);
      if (!role) continue;
      if (const auto parsed = roleFromName(json_object_get_string(role))) config.roles[id] = *parsed;
    }
  }
  return true;
}

std::string configPath() {
  const char* base = std::getenv("XDG_CONFIG_HOME");
  if (base && *base) return std::string(base) + "/omarchy-couch/config.json";
  const char* home = std::getenv("HOME");
  return std::string(home ? home : "") + "/.config/omarchy-couch/config.json";
}

Config loadConfig(const std::string& path) {
  Config config;
  std::ifstream file(path);
  if (!file) return config;  // Nothing saved yet: defaults.
  std::stringstream text;
  text << file.rdbuf();
  if (!parseConfig(text.str(), config)) log::warning("config_invalid", {{"action", "using defaults"}});
  return config;
}

}  // namespace couch
