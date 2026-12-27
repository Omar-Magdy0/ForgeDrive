#include "ForgeTool.h"
#include "McpArguments.h"
#include <format>
namespace {
struct HistoryInput {
  std::string        action, component;
  bool               diagnostics;
  unsigned long long after, id;
  unsigned           limit;
};
struct LogInput {
  std::string        action, component, severity;
  unsigned long long after, id;
  unsigned           limit;
};
} // namespace
void ForgeTool::Register(Mcp& mcp) {
  connectionPage.Register(mcp);
  RegisterLaunch(mcp);
  RegisterRpc(mcp);
  RegisterState(mcp);
  RegisterHistory(mcp);
}
void ForgeTool::RegisterHistory(Mcp& mcp) {
  mcp.Register<LogInput>("logs", "list [component,severity=ERR|INFO,id=operation,after,limit].", [this](const Json& args) {
    Fields(args, {"id", "component", "severity", "after", "limit"});
    if (String(args, "action") != "list") throw std::invalid_argument("Expected list");
    auto limit = Number(args, "limit", 10, 32);
    if (!limit) throw std::invalid_argument("limit must be 1-32");
    auto after     = Number(args, "after", 0, UINT64_MAX);
    auto id        = Number(args, "id", 0, UINT64_MAX);
    auto component = args.contains("component") ? String(args, "component") : "";
    auto severity  = args.contains("severity") ? String(args, "severity") : "";
    if (!severity.empty() && severity != "ERR" && severity != "INFO") throw std::invalid_argument("Expected ERR or INFO");
    Json::array_t rows;
    for (auto& log : operations.Logs()) {
      if (log.id <= after || (id && id != log.operation) || (!component.empty() && component != log.component) ||
          (!severity.empty() && severity != log.severity))
        continue;
      rows.emplace_back(std::format("{} {:%H:%M:%S} {} {} op={} {}", log.id, std::chrono::floor<std::chrono::seconds>(log.time), log.severity, log.component,
                                    log.operation, log.message));
      if (rows.size() > limit) {
        if (after) {
          rows.pop_back();
          break;
        }
        rows.erase(rows.begin());
      }
    }
    return Json(rows);
  });
  mcp.Register<HistoryInput>("history", "list [component,after,limit] or get by operation id [diagnostics=true].", [this](const Json& args) {
    auto action = String(args, "action");
    if (action == "get") {
      Fields(args, {"id", "diagnostics"});
      if (args.contains("diagnostics") && !args["diagnostics"].is_boolean()) throw std::invalid_argument("Expected diagnostics boolean");
      auto id = Number(args, "id", 0, UINT64_MAX);
      if (!id) throw std::invalid_argument("Expected operation id");
      for (auto& record : operations.Records())
        if (record.id == id) {
          Json result         = Status(record.resource, record.status);
          result["operation"] = id;
          result["action"]    = record.action;
          if (!record.detail.empty()) result["detail"] = record.detail;
          if (!record.parameters.empty()) result["args"] = record.parameters;
          result["component"] = record.component;
          if (args.contains("diagnostics") && args["diagnostics"].get<bool>()) {
            for (auto& log : operations.Logs())
              if (log.operation == id) result["diagnostic"] = log.message;
          }
          return result;
        }
      throw std::invalid_argument("Unknown operation. Use history list");
    }
    if (action != "list") throw std::invalid_argument("Expected list or history get");
    Fields(args, {"component", "after", "limit"});
    auto limit = Number(args, "limit", 10, 32);
    if (!limit) throw std::invalid_argument("limit must be 1-32");
    auto          after     = Number(args, "after", 0, UINT64_MAX);
    auto          component = args.contains("component") ? String(args, "component") : "";
    Json::array_t rows;
    for (auto& record : operations.Records()) {
      if (record.id <= after || (!component.empty() && component != record.component)) continue;
      rows.emplace_back(std::format("{} {:%H:%M:%S} {} {} {} {}", record.id, std::chrono::floor<std::chrono::seconds>(record.time), record.component,
                                    record.action, record.resource, record.status));
      if (rows.size() > limit) {
        if (after) {
          rows.pop_back();
          break;
        }
        rows.erase(rows.begin());
      }
    }
    return Json(rows);
  });
}
