#pragma once
#include "Fdrpc.pb.h"
#include "Operations.h"
#include "RpcDef.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <future>
#include <google/protobuf/compiler/importer.h>
#include <google/protobuf/descriptor.h>
#include <google/protobuf/descriptor.pb.h>
#include <google/protobuf/dynamic_message.h>
#include <map>
#include <memory>
#include <mutex>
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
class FdrpcSchema {
  friend class FdrpcRegistry;
  uint32_t                                                fingerprint_ = 0;
  ErrorCollector                                          errors;
  google::protobuf::compiler::DiskSourceTree              tree;
  google::protobuf::compiler::Importer                    importer{&tree, &errors};
  std::unique_ptr<google::protobuf::DescriptorPool>       artifactPool;
  mutable google::protobuf::DynamicMessageFactory         factory;
  std::vector<const google::protobuf::ServiceDescriptor*> services_;
public:
  uint32_t                                   Fingerprint() const { return fingerprint_; }
  const auto&                                Services() const { return services_; }
  std::unique_ptr<google::protobuf::Message> New(const google::protobuf::Descriptor* type) const {
    if (type->file()->pool() != (artifactPool ? artifactPool.get() : importer.pool())) throw std::invalid_argument("Foreign message type");
    return std::unique_ptr<google::protobuf::Message>(factory.GetPrototype(type)->New());
  }
};
class FdrpcRegistry {
public:
  using Handle = std::shared_ptr<const FdrpcSchema>;
  using Path   = std::filesystem::path;
  void   SetPaths(std::vector<Path> paths);
  Handle Resolve(const Path& name);
  Handle Load(const Path& file);
  Handle ResolveFingerprint(uint32_t fingerprint);
  Handle ResolveDevice(const std::string& product, uint32_t fingerprint);
private:
  std::mutex                                 mutex;
  std::vector<Path>                          paths;
  std::map<Path, std::shared_future<Handle>> resolved;
  uint64_t                                   pathVersion = 0;
  std::map<std::string, Handle>              schemas;
  Handle                                     Import(const Path& file, const std::vector<Path>& roots);
};
class FdrpcSession {
public:
  using Message = google::protobuf::Message;
  using Method  = google::protobuf::MethodDescriptor;
  using Field   = google::protobuf::FieldDescriptor;
  using Clock   = std::chrono::steady_clock;
  struct CallHandle {
    std::function<void(const Message*)> completion;
    uint16_t                            rid{};
    std::unique_ptr<Message>            arg;
    std::unique_ptr<Message>            ret;
    const Method*                       desc      = nullptr;
    unsigned long long                  operation = 0;
    bool                                complete  = true;
    Clock::time_point                   deadline;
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
  Operations*                               operations;
  FdrpcRegistry::Handle                     schema;
  std::shared_future<FdrpcRegistry::Handle> loading;
  CallHandle                                direct;
  std::unique_ptr<Message>                  getterArgs;
  std::unique_ptr<Message>                  submitted;
  CallHandle*                               active      = nullptr;
  uint16_t                                  nextRequest = 0;
  void                                      Finish(std::string status, std::string detail = {});
public:
  explicit FdrpcSession(Operations* history = nullptr) : operations(history) {}
  FdrpcSession(const FdrpcSession&)                                = delete;
  FdrpcSession&                     operator=(const FdrpcSession&) = delete;
  void                              Attach(FdrpcRegistry::Handle handle);
  void                              AttachWhenReady(std::shared_future<FdrpcRegistry::Handle> future) { loading = std::move(future); }
  const auto&                       Schema() const { return schema; }
  std::string                       err;
  std::vector<std::string>          dispatchErr;
  CallHandle                        callHdl;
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
  std::vector<const Method*> Search(std::string_view name, bool exact = false) const {
    if (!schema) return {};
    return FindRpcMethods(schema->Services(), name, exact);
  }
  static const Method*     Getter(const Method* setter);
  Message*                 GetterArgs() const { return getterArgs.get(); }
  void                     SelectRead(const Method* setter);
  void                     PrepareRead(const Method* setter);
  bool                     ReadReady(const Method* setter);
  void                     DiscardRead();
  std::unique_ptr<Message> MapRead(const Method* setter, const Message& args, const Message& reply);
  void                     PrepareUpdate(const Method* setter, const std::string& args, const std::string& changes, std::function<void(std::string)> ready);
  void                     Prepare(const Method* method, const std::string& args);
  void                     OnReply(std::function<void(const Message*)> callback) { direct.completion = std::move(callback); }
  bool                     Busy() const { return active != nullptr; }
  unsigned long long       OperationId() const { return direct.operation; }
  void                     Cancel(std::string reason);
  static uint32_t          GetRpcId(const Method* method);
  static bool              Deserialize(Message* msg, const std::vector<uint8_t>& data);
  void                     Update();
  bool                     Call(std::vector<uint8_t>& data, bool byName = false);
  Rpc::RpcType             Process(std::span<uint8_t> data);
};
