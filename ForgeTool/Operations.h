#pragma once
#include <algorithm>
#include <chrono>
#include <deque>
#include <iostream>
#include <string>
struct Operation {
  unsigned long long                    id;
  std::chrono::system_clock::time_point time;
  std::string                           component, action, resource, status, detail, parameters;
};
struct Diagnostic {
  unsigned long long                    id, operation;
  std::chrono::system_clock::time_point time;
  std::string                           component, severity, message;
};
class Operations {
  std::deque<Diagnostic> diagnostics;
  unsigned long long     nextLog = 1;
  std::deque<Operation>  records;
  unsigned long long     next = 1;
public:
  const auto& Logs() const { return diagnostics; }
  void        Log(const Operation& record, std::string severity) {
    if (diagnostics.size() == 256) diagnostics.pop_front();
    auto message = record.action + " resource=" + record.resource + " status=" + record.status;
    if (severity == "ERR") message += " " + record.detail.substr(0, 160);
    std::replace(message.begin(), message.end(), '\n', ' ');
    diagnostics.push_back({nextLog++, record.id, std::chrono::system_clock::now(), record.component, severity, message});
    if (severity == "ERR") std::cerr << "ERR " << record.component << " operation=" << record.id << " " << message << '\n';
  }
  const auto&        Records() const { return records; }
  unsigned long long Begin(std::string component, std::string action, std::string resource) {
    if (records.size() == 256) {
      auto it = std::ranges::find_if(records, [](auto& record) { return record.status != "pending"; });
      if (it == records.end()) throw std::runtime_error("Operation capacity reached");
      records.erase(it);
    }
    records.push_back({next++, std::chrono::system_clock::now(), component, action, resource, "pending", {}, {}});
    return records.back().id;
  }
  std::string& Parameters(unsigned long long id) {
    for (auto& record : records)
      if (record.id == id) return record.parameters;
    throw std::logic_error("Unknown operation");
  }
  void Finish(unsigned long long id, std::string status, std::string detail = {}) {
    for (auto& record : records)
      if (record.id == id) {
        record.status = status;
        record.detail = detail.substr(0, 4096);
        Log(record, status == "ok" ? "INFO" : "ERR");
        return;
      }
  }
};
