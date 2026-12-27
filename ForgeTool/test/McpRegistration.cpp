#include "Mcp.h"
#include <cassert>
#include <stdexcept>
int main() {
  Mcp       server;
  Mcp::Json schema;
  schema["type"] = "object";
  server.Add("sample", "test", schema, [](const auto& value) { return value; });
  try {
    server.Add("sample", "duplicate", schema, [](const auto& value) { return value; });
    assert(false);
  } catch (const std::logic_error&) {}
}
