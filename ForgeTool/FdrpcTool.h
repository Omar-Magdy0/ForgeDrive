#pragma once
#include "Fdrpc.pb.h"
#include "ForgeTool.h"
#include "RpcDef.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <google/protobuf/compiler/importer.h>
#include <google/protobuf/descriptor.h>
#include <google/protobuf/dynamic_message.h>
#include <memory>
#include <functional>
#include <span>
#include <string_view>
#include <unordered_set>
#include <vector>
class ErrorCollector : public google::protobuf::compiler::MultiFileErrorCollector {
  struct Diagnostic {
    bool        is_error;
    std::string filename;
    int         line;
    int         column;
    std::string message;
  };
public:
  std::vector<Diagnostic> diagnostics;
  void                    AddError(const std::string& filename, int line, int column, const std::string& message) override {
    diagnostics.push_back({true, filename, line, column, message});
  }
  void AddWarning(const std::string& filename, int line, int column, const std::string& message) override {
    diagnostics.push_back({false, filename, line, column, message});
  }
  std::string toString() const {
    std::string result;
    for (const auto& d : diagnostics) {
      result += (d.is_error ? "[ERROR] " : "[WARNING] ") + d.filename;
      if (d.line >= 0) result += ":" + std::to_string(d.line + 1) + ":" + std::to_string(d.column + 1);
      result += ": " + d.message + "\n";
    }
    return result;
  }
};
class FdrpcTool {
public:
  using Message = google::protobuf::Message;
  using Method  = google::protobuf::MethodDescriptor;
  using Field   = google::protobuf::FieldDescriptor;
  using Clock   = std::chrono::steady_clock;
  struct CallHandle {
    std::function<void(const Message*)> completion;
    uint16_t                 rid;
    std::unique_ptr<Message> arg;
    std::unique_ptr<Message> ret;
    const Method*            desc     = nullptr;
    unsigned long long       operation = 0;
    bool                     complete = true;
    Clock::time_point        deadline;
  };
  struct ErrHandle {
    uint16_t         id;
    uint16_t         rid;
    Rpc::DispatchSts err;
  };
  struct NotificationHandle {};
  Rpc::RpcType              lastType;
  std::chrono::milliseconds timeout{100};
  ErrHandle                 errHdl;
  NotificationHandle        notifyHdl;
private:
  ForgeTool&                                              fg;
  ErrorCollector                                          error_collector;
  google::protobuf::compiler::DiskSourceTree              source_tree;
  std::unique_ptr<google::protobuf::compiler::Importer>   importer;
  google::protobuf::DynamicMessageFactory                 factory;
  const google::protobuf::FileDescriptor*                 fdesc = nullptr;
  std::vector<const google::protobuf::ServiceDescriptor*> services_;
  //"Generic" render states
  std::string              err;
  std::vector<std::string> dispatchErr;
  char                     search[128]{};
public:
  // Destroy dynamic messages before the factory and imported descriptors.
  CallHandle callHdl;
private:
  CallHandle               direct;
  CallHandle*              active      = nullptr;
  uint16_t                 nextRequest = 0;
  void                     Finish(std::string status, std::string detail = {});
  size_t                   selectedService_ = 0;
  int                      selectedMethod_  = 0;
public:
  FdrpcTool(ForgeTool& fg_, std::vector<std::filesystem::path> paths, const std::filesystem::path file) : fg(fg_) {
    for (const auto& path : paths) source_tree.MapPath("", path.string());
    importer = std::make_unique<google::protobuf::compiler::Importer>(&source_tree, &error_collector);
    fdesc    = importer->Import(file);
    services_.clear();
    std::unordered_set<const google::protobuf::FileDescriptor*> visited;
    CollectServices(fdesc, services_, visited);
    selectedService_ = 0;
    selectedMethod_  = 0;
    if (error_collector.diagnostics.size() > 0) {
      err = error_collector.toString();
      err.push_back('\0');
    }
    callHdl.complete = true;
    callHdl.rid      = 0;
  }
  static void CollectServices(const google::protobuf::FileDescriptor* file, std::vector<const google::protobuf::ServiceDescriptor*>& services,
                              std::unordered_set<const google::protobuf::FileDescriptor*>& visited) {
    if (!file || !visited.insert(file).second) return;
    for (int i = 0; i < file->service_count(); ++i) services.push_back(file->service(i));
    for (int i = 0; i < file->dependency_count(); ++i) CollectServices(file->dependency(i), services, visited);
  }
  static std::vector<const Method*> FindRpcMethods(std::span<const google::protobuf::ServiceDescriptor* const> services, std::string_view name, bool exact) {
    std::vector<const Method*> matches;
    for (auto* service : services) {
      for (int i = 0; i < service->method_count(); ++i) {
        auto* method = service->method(i);
        if (exact && method->full_name() == name) return {method};
        if (exact ? method->name() == name || service->name() + "." + method->name() == name : method->full_name().contains(name)) matches.push_back(method);
      }
    }
    std::ranges::sort(matches, {}, [](auto* method) { return method->full_name(); });
    return matches;
  }
  std::vector<const Method*> Search(std::string_view name, bool exact = false) const { return FindRpcMethods(services_, name, exact); }
  const Method*              Selected() const;
  void                       Select(const Method* method);
  void                       Prepare(const Method* method, const std::string& args);
  void OnReply(std::function<void(const Message*)> callback) { direct.completion = std::move(callback); }
  bool                       Busy() const { return active != nullptr; }
  unsigned long long         OperationId() const { return direct.operation; }
  void                       Cancel(std::string reason);
  const Method*   MethodSelection();
  static bool     DrawOneofInput(Message* msg, const Field* field);
  static void     DrawFieldInputRepeated(Message* msg, const Field* field);
  static void     DrawFieldInput(Message* msg, const Field* field);
  static void     DrawMessageInput(Message* msg, const std::string& name = "");
  static void     DrawMessageOutput(Message* msg, const std::string& name = "");
  static uint32_t GetRpcId(const Method* method);
  static bool     Deserialize(Message* msg, const std::vector<uint8_t>& data);
  void            Update();
  bool                       Call(std::vector<uint8_t>& data, bool byName = false);
  Rpc::RpcType    Process(std::span<uint8_t> data);
  void            DrawError(ImVec2 dim);
  bool            RenderRpcEx(ImVec2 dim);
  bool            RenderRpcRet(ImVec2 dim);
};
