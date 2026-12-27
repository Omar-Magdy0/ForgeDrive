#include "Mcp.h"
#include <future>
#include <glaze/net/http_server.hpp>
#include <map>
using Json = Mcp::Json;
struct Mcp::Impl {
  std::map<std::string, Handler> handlers;
  Json::array_t                  tools;
  std::mutex                     mutex;
  std::function<void()>          pending;
  bool stopping = false;
  glz::http_server<>             server;
  Json                           Call(const std::string& name, Json args) {
    if (!handlers.contains(name)) throw std::invalid_argument("Unknown tool. Use tools/list");
    auto task   = std::make_shared<std::packaged_task<Json()>>([this, name, args = std::move(args)] { return handlers.at(name)(args); });
    auto future = task->get_future();
    {
      std::lock_guard lock(mutex);
      if (stopping) throw std::runtime_error("GUI unavailable");
      pending = [task] { (*task)(); };
    }
    if (future.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
      std::lock_guard lock(mutex);
      if (pending) {
        pending = {};
        throw std::runtime_error("GUI unavailable");
      }
      throw std::runtime_error("Operation started. Check history before retrying");
    }
    return future.get();
  }
  void Handle(const glz::request& req, glz::response& res, const std::string& token) {
    auto header = [&](std::string_view key) { return req.headers.first_value(key).value_or(""); };
    if (header("Host") != "127.0.0.1:8765" || req.headers.contains("Origin")) {
      res.status(403);
      return;
    }
    if (header("Authorization") != "Bearer " + token) {
      res.status(401).header("WWW-Authenticate", "Bearer");
      return;
    }
    auto contentType = header("Content-Type");
    if (contentType != "application/json" && !contentType.starts_with("application/json;")) {
      res.status(415);
      return;
    }
    auto accept = header("Accept");
    if (!accept.contains("application/json") || !accept.contains("text/event-stream")) {
      res.status(406);
      return;
    }
    if (req.headers.contains("MCP-Protocol-Version") && header("MCP-Protocol-Version") != "2025-06-18") {
      res.status(400);
      return;
    }
    Json request, reply;
    reply["jsonrpc"] = "2.0";
    reply["id"]      = nullptr;
    auto error       = [&](int code, std::string message) {
      reply["error"]["code"]    = code;
      reply["error"]["message"] = message;
    };
    if (glz::validate_json(req.body) || glz::read_json(request, req.body)) error(-32700, "Invalid JSON");
    else if (!request.is_object() || !request.contains("jsonrpc") || !request["jsonrpc"].is_string() || request["jsonrpc"].get_string() != "2.0" ||
             !request.contains("method") || !request["method"].is_string() ||
             (request.contains("id") && !request["id"].is_string() && !request["id"].is_int64() && !request["id"].is_uint64()))
      error(-32600, "Invalid request");
    else if (request.contains("params") && !request["params"].is_object()) error(-32602, "Expected params object");
    else if (!request.contains("id")) {
      if (!request["method"].get_string().starts_with("notifications/")) {
        res.status(400);
        return;
      }
      res.status(202);
      return;
    } else {
      reply["id"]       = request["id"];
      const auto method = request["method"].get<std::string>();
      auto&      result = reply["result"];
      result            = Json::object_t{};
      if (method == "initialize" &&
          (!request.contains("params") || !request["params"].contains("protocolVersion") || !request["params"]["protocolVersion"].is_string() ||
           !request["params"].contains("clientInfo") || !request["params"]["clientInfo"].is_object() || !request["params"].contains("capabilities") ||
           !request["params"]["capabilities"].is_object())) {
        reply.get_object().erase("result");
        error(-32602, "Expected protocolVersion, clientInfo and capabilities");
      } else if (method == "initialize") {
        result["protocolVersion"]       = "2025-06-18";
        result["capabilities"]["tools"] = Json::object_t{};
        result["serverInfo"]["name"]    = "ForgeTool";
        result["serverInfo"]["version"] = "1.0";
      } else if (method == "tools/list") result["tools"] = tools;
      else if (method == "tools/call") {
        auto& params = request["params"];
        if (!params.is_object() || !params.contains("name") || !params["name"].is_string() || !handlers.contains(params["name"].get<std::string>()) ||
            (params.contains("arguments") && !params["arguments"].is_object())) {
          reply.get_object().erase("result");
          error(-32602, "Expected known tool and arguments object");
        } else {
          Json content;
          content["type"] = "text";
          try {
            auto value = Call(params["name"].get<std::string>(), params.contains("arguments") ? params["arguments"] : Json(Json::object_t{}));
            auto text  = glz::write_json(value).value();
            if (text.size() > 16384) throw std::runtime_error("Result too large. Reduce limit");
            content["text"] = text;
          } catch (const std::exception& e) {
            result["isError"] = true;
            content["text"]   = std::string(e.what()).substr(0, 512);
          }
          result["content"] = Json::array_t{content};
        }
      } else if (method != "ping") {
        reply.get_object().erase("result");
        error(-32601, "Unknown method");
      }
    }
    res.content_type("application/json");
    res.response_body = glz::write_json(reply).value();
  }
};
Mcp::Mcp() : impl(std::make_unique<Impl>()) {}
Mcp::~Mcp() {
  {
    std::lock_guard lock(impl->mutex);
    impl->stopping = true;
    impl->pending = {};
  }
  impl->server.stop();
}
void Mcp::Add(std::string name, std::string description, Json schema, Handler handler) {
  if (!impl->handlers.emplace(name, std::move(handler)).second) throw std::logic_error("Duplicate tool");
  Json tool;
  tool["name"]        = name;
  tool["description"] = description;
  tool["inputSchema"] = schema;
  impl->tools.push_back(tool);
}
void Mcp::Start(const std::string& token) {
  if (token.size() < 32) throw std::invalid_argument("FORGETOOL_MCP_TOKEN requires at least 32 characters");
  impl->server.max_request_body_size(16384).max_request_header_size(8192);
  impl->server.post("/mcp", [this, token](const auto& req, auto& res) { impl->Handle(req, res, token); });
  impl->server.get("/mcp", [](const auto&, auto& res) { res.status(405); });
  impl->server.bind("127.0.0.1", 8765).start(1);
}
void Mcp::Poll() {
  std::function<void()> task;
  {
    std::lock_guard lock(impl->mutex);
    task = std::move(impl->pending);
  }
  if (task) task();
}
