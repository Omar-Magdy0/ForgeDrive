#include "McpArguments.h"
std::string String(const Json& args, std::string key) {
  if (!args.contains(key) || !args[key].is_string() || args[key].get_string().empty() || args[key].get_string().size() > 128)
    throw std::invalid_argument("Expected " + key + " string (1-128 characters)");
  return args[key].get_string();
}
uint64_t Number(const Json& args, std::string key, uint64_t fallback, uint64_t max) {
  if (!args.contains(key)) return fallback;
  if (!args[key].is_uint64() || args[key].get<uint64_t>() > max) throw std::invalid_argument("Invalid " + key + " integer");
  return args[key].get<uint64_t>();
}
void Fields(const Json& args, std::initializer_list<std::string_view> allowed) {
  for (auto& [key, value] : args.get_object())
    if (key != "action" && std::ranges::find(allowed, key) == allowed.end()) throw std::invalid_argument("Unexpected " + key + " for action");
}
Json Page(const Json& args, const Json::array_t& items) {
  auto offset = std::min<size_t>(items.size(), Number(args, "offset", 0, 65535));
  auto limit  = Number(args, "limit", 12, 32);
  if (!limit) throw std::invalid_argument("limit must be 1-32");
  auto end = std::min<size_t>(items.size(), offset + limit);
  Json result;
  result["items"] = Json::array_t(items.begin() + offset, items.begin() + end);
  if (end < items.size()) result["next"] = end;
  return result;
}
Json Status(std::string id, std::string status) {
  Json reply;
  reply["id"]     = id;
  reply["status"] = status;
  return reply;
}
