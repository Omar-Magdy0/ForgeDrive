#pragma once
#include <functional>
#include <glaze/json/generic.hpp>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
class Mcp {
public:
  using Json    = glz::generic_sorted_u64;
  using Handler = std::function<Json(const Json&)>;
  template <typename T> void Register(std::string name, std::string description, Handler handler, std::initializer_list<std::string_view> actions = {});
  void                       Add(std::string name, std::string description, Json schema, Handler handler);
  Mcp();
  ~Mcp();
  void Start(const std::string& token);
  void Poll();
private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};
