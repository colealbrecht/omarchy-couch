#include "Protocol.hpp"

#include <json-c/json.h>

#include <cmath>
#include <map>
#include <memory>

namespace couch {
namespace {

struct JsonDeleter {
  void operator()(json_object* object) const { json_object_put(object); }
};
struct TokenerDeleter {
  void operator()(json_tokener* tokener) const { json_tokener_free(tokener); }
};
using JsonPtr = std::unique_ptr<json_object, JsonDeleter>;

std::optional<std::string> stringMember(json_object* object, const char* key, size_t limit) {
  json_object* value = nullptr;
  if (!json_object_object_get_ex(object, key, &value) || !json_object_is_type(value, json_type_string))
    return std::nullopt;
  const auto length = static_cast<size_t>(json_object_get_string_len(value));
  if (length == 0 || length > limit) return std::nullopt;
  return std::string(json_object_get_string(value), length);
}

std::optional<double> numberMember(json_object* object, const char* key, double low, double high) {
  json_object* value = nullptr;
  if (!json_object_object_get_ex(object, key, &value)) return std::nullopt;
  if (!json_object_is_type(value, json_type_double) && !json_object_is_type(value, json_type_int))
    return std::nullopt;
  const double number = json_object_get_double(value);
  if (!std::isfinite(number) || number < low || number > high) return std::nullopt;
  return number;
}

const std::map<std::string_view, unsigned>& namedKeys() {
  static const std::map<std::string_view, unsigned> keys = {
      {"Enter", KEY_ENTER},     {"Escape", KEY_ESC},   {"Tab", KEY_TAB},       {"Backspace", KEY_BACKSPACE},
      {"Space", KEY_SPACE},     {"Delete", KEY_DELETE}, {"Up", KEY_UP},        {"Down", KEY_DOWN},
      {"Left", KEY_LEFT},       {"Right", KEY_RIGHT},  {"Home", KEY_HOME},     {"End", KEY_END},
      {"PageUp", KEY_PAGEUP},   {"PageDown", KEY_PAGEDOWN}};
  return keys;
}

CommandResult fail(const char* code) { return {std::nullopt, code}; }

json_object* text(const std::string& value) {
  return json_object_new_string_len(value.data(), static_cast<int>(value.size()));
}

JsonPtr event(const char* type) {
  JsonPtr object(json_object_new_object());
  json_object_object_add(object.get(), "type", json_object_new_string(type));
  return object;
}

std::string serialize(const JsonPtr& object) {
  return std::string(json_object_to_json_string_ext(object.get(), JSON_C_TO_STRING_NOSLASHESCAPE)) + "\n";
}

void addDevice(json_object* object, const DeviceInfo& device) {
  json_object_object_add(object, "id", text(device.id));
  json_object_object_add(object, "kind",
                         json_object_new_string(device.kind == DeviceKind::Remote ? "remote" : "gamepad"));
  json_object_object_add(object, "name", text(device.name));
  json_object_object_add(object, "family", text(device.family));
  if (device.battery) json_object_object_add(object, "battery", json_object_new_int(*device.battery));
}

void addError(json_object* object, const ErrorInfo& error) {
  json_object_object_add(object, "code", text(error.code));
  json_object_object_add(object, "message", text(error.message));
}

}  // namespace

CommandResult parseCommand(std::string_view line) {
  if (line.size() > kMaxLineBytes) return fail("line_too_long");
  const std::unique_ptr<json_tokener, TokenerDeleter> tokener(json_tokener_new_ex(4));
  json_tokener_set_flags(tokener.get(), JSON_TOKENER_STRICT | JSON_TOKENER_VALIDATE_UTF8);
  const std::string terminated(line);  // The terminating NUL tells json-c the text is complete.
  const JsonPtr root(
      json_tokener_parse_ex(tokener.get(), terminated.c_str(), static_cast<int>(terminated.size() + 1)));
  if (json_tokener_get_error(tokener.get()) != json_tokener_success || !root ||
      !json_object_is_type(root.get(), json_type_object))
    return fail("invalid_json");

  const auto name = stringMember(root.get(), "cmd", 32);
  if (!name) return fail("missing_cmd");

  Command command;
  if (*name == "get_state") {
    command.type = Command::Type::GetState;
  } else if (*name == "ping") {
    command.type = Command::Type::Ping;
  } else if (*name == "reload_config") {
    command.type = Command::Type::ReloadConfig;
  } else if (*name == "set_mode") {
    command.type = Command::Type::SetMode;
    const auto mode = modeFromName(stringMember(root.get(), "mode", 32).value_or(""));
    if (!mode) return fail("invalid_mode");
    command.mode = *mode;
  } else if (*name == "rumble") {
    command.type = Command::Type::Rumble;
    const auto id = stringMember(root.get(), "deviceId", kMaxIdBytes);
    const auto weak = numberMember(root.get(), "weak", 0, 1);
    const auto strong = numberMember(root.get(), "strong", 0, 1);
    const auto duration = numberMember(root.get(), "durationMs", 1, 1000);
    if (!id || !weak || !strong || !duration) return fail("invalid_rumble");
    command.deviceId = *id;
    command.weak = *weak;
    command.strong = *strong;
    command.durationMs = static_cast<int>(*duration);
  } else if (*name == "emit_key") {
    command.type = Command::Type::EmitKey;
    const auto key = namedKeys().find(stringMember(root.get(), "key", 32).value_or(""));
    if (key == namedKeys().end()) return fail("invalid_key");
    command.keyCode = key->second;
  } else if (*name == "emit_text") {
    command.type = Command::Type::EmitText;
    const auto typed = stringMember(root.get(), "text", kMaxTextBytes);
    if (!typed) return fail("invalid_text");
    for (char c : *typed)
      if (!strokeFor(c)) return fail("unsupported_text");
    command.text = *typed;
  } else if (*name == "classify_device") {
    command.type = Command::Type::ClassifyDevice;
    const auto id = stringMember(root.get(), "id", kMaxIdBytes);
    const auto role = roleFromName(stringMember(root.get(), "role", 32).value_or(""));
    if (!id || !role) return fail("invalid_classification");
    command.deviceId = *id;
    command.role = *role;
  } else {
    return fail("unknown_cmd");
  }
  return {command, ""};
}

std::optional<KeyStroke> strokeFor(char c) {
  static const std::map<char, KeyStroke> strokes = [] {
    std::map<char, KeyStroke> map;
    const auto row = [&map](std::string_view plain, std::string_view shifted,
                            std::initializer_list<unsigned> codes) {
      size_t i = 0;
      for (unsigned code : codes) {
        map[plain[i]] = {code, false};
        map[shifted[i]] = {code, true};
        ++i;
      }
    };
    row("`1234567890-=", "~!@#$%^&*()_+",
        {KEY_GRAVE, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9, KEY_0, KEY_MINUS, KEY_EQUAL});
    row("qwertyuiop[]\\", "QWERTYUIOP{}|",
        {KEY_Q, KEY_W, KEY_E, KEY_R, KEY_T, KEY_Y, KEY_U, KEY_I, KEY_O, KEY_P, KEY_LEFTBRACE, KEY_RIGHTBRACE,
         KEY_BACKSLASH});
    row("asdfghjkl;'", "ASDFGHJKL:\"",
        {KEY_A, KEY_S, KEY_D, KEY_F, KEY_G, KEY_H, KEY_J, KEY_K, KEY_L, KEY_SEMICOLON, KEY_APOSTROPHE});
    row("zxcvbnm,./", "ZXCVBNM<>?",
        {KEY_Z, KEY_X, KEY_C, KEY_V, KEY_B, KEY_N, KEY_M, KEY_COMMA, KEY_DOT, KEY_SLASH});
    map[' '] = {KEY_SPACE, false};
    return map;
  }();
  const auto found = strokes.find(c);
  return found == strokes.end() ? std::nullopt : std::optional(found->second);
}

std::string deviceAddedEvent(const DeviceInfo& device) {
  const JsonPtr object = event("device_added");
  addDevice(object.get(), device);
  return serialize(object);
}

std::string deviceRemovedEvent(const std::string& id) {
  const JsonPtr object = event("device_removed");
  json_object_object_add(object.get(), "id", text(id));
  return serialize(object);
}

std::string inputEvent(const std::string& deviceId, const std::string& action, bool isRepeat) {
  const JsonPtr object = event("input");
  json_object_object_add(object.get(), "deviceId", text(deviceId));
  json_object_object_add(object.get(), "action", text(action));
  json_object_object_add(object.get(), "repeat", json_object_new_boolean(isRepeat));
  return serialize(object);
}

std::string modeChangedEvent(Mode mode, const std::string& reason) {
  const JsonPtr object = event("mode_changed");
  json_object_object_add(object.get(), "mode", text(std::string(modeName(mode))));
  json_object_object_add(object.get(), "reason", text(reason));
  return serialize(object);
}

std::string stateEvent(Mode mode, const std::vector<DeviceInfo>& devices, bool isGrabActive,
                       const std::vector<ErrorInfo>& errors) {
  const JsonPtr object = event("state");
  json_object_object_add(object.get(), "version", json_object_new_string(COUCHD_VERSION));
  json_object_object_add(object.get(), "mode", text(std::string(modeName(mode))));
  json_object* list = json_object_new_array();
  for (const DeviceInfo& device : devices) {
    json_object* entry = json_object_new_object();
    addDevice(entry, device);
    json_object_array_add(list, entry);
  }
  json_object_object_add(object.get(), "devices", list);
  json_object_object_add(object.get(), "grabActive", json_object_new_boolean(isGrabActive));
  json_object* problems = json_object_new_array();
  for (const ErrorInfo& error : errors) {
    json_object* entry = json_object_new_object();
    addError(entry, error);
    json_object_array_add(problems, entry);
  }
  json_object_object_add(object.get(), "errors", problems);
  return serialize(object);
}

std::string errorEvent(const ErrorInfo& error) {
  const JsonPtr object = event("error");
  addError(object.get(), error);
  return serialize(object);
}

std::string pongEvent() { return serialize(event("pong")); }

}  // namespace couch
