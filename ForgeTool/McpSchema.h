#pragma once
#include "Mcp.h"
#include <glaze/json/schema.hpp>
template <typename T> void Mcp::Register(std::string name, std::string description, Handler handler, std::initializer_list<std::string_view> actions) {
  Json generated;
  if (glz::read_json(generated, glz::write_json_schema<T>().value())) throw std::runtime_error("Invalid tool schema");
  Json schema;
  schema["type"]                 = "object";
  schema["additionalProperties"] = false;
  schema["required"]             = Json::array_t{"action"};
  for (const auto& [key, field] : generated["properties"].get_object()) {
    auto& property   = schema["properties"][key];
    property["type"] = field.contains("$ref") ? generated["$defs"][field["$ref"].get<std::string>().substr(8)]["type"] : field["type"];
    if (key == "args") property["type"] = "object";
  }
  if (actions.size()) schema["properties"]["action"]["enum"] = Json::array_t(actions.begin(), actions.end());
  Add(std::move(name), std::move(description), std::move(schema), std::move(handler));
}
