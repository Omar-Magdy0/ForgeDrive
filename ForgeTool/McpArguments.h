#pragma once
#include "McpSchema.h"
using Json = Mcp::Json;
std::string String(const Json& args, std::string key);
uint64_t    Number(const Json& args, std::string key, uint64_t fallback, uint64_t max);
void        Fields(const Json& args, std::initializer_list<std::string_view> allowed);
Json        Page(const Json& args, const Json::array_t& items);
Json        Status(std::string id, std::string status);
