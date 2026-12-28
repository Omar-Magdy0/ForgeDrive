#include "FdrpcSession.h"
#include "Abf.h"
#include <zlib.h>
#include <fstream>
#include <format>
#include <google/protobuf/util/json_util.h>
void FdrpcRegistry::SetPaths(std::vector<Path> roots) {
  std::lock_guard lock(mutex);
  paths = std::move(roots);
  ++pathVersion;
  resolved.clear();
}
FdrpcRegistry::Handle FdrpcRegistry::Resolve(const Path& name) {
  if (name.empty() || name.is_absolute()) throw std::invalid_argument("Expected relative schema name");
  std::vector<Path>          roots;
  std::shared_future<Handle> result;
  std::promise<Handle>       pending;
  uint64_t                   version = 0;
  {
    std::lock_guard lock(mutex);
    if (auto it = resolved.find(name); it != resolved.end()) {
      result = it->second;
    } else {
      version = pathVersion;
      roots   = paths;
      resolved.emplace(name, pending.get_future().share());
    }
  }
  if (result.valid()) return result.get();
  try {
    for (const auto& root : roots) {
      if (!std::filesystem::is_regular_file(root / name)) continue;
      auto handle = Import(root / name, roots);
      pending.set_value(handle);
      return handle;
    }
    throw std::runtime_error("Schema missing: " + name.string());
  } catch (...) {
    std::lock_guard lock(mutex);
    if (version == pathVersion) resolved.erase(name);
    pending.set_exception(std::current_exception());
    throw;
  }
}
FdrpcRegistry::Handle FdrpcRegistry::Load(const Path& file) {
  std::vector<Path> roots;
  {
    std::lock_guard lock(mutex);
    roots = paths;
  }
  return Import(file, roots);
}
FdrpcRegistry::Handle FdrpcRegistry::Import(const Path& file, const std::vector<Path>& roots) {
  auto candidate = std::make_shared<FdrpcSchema>();
  candidate->tree.MapPath("", file.parent_path().empty() ? "." : file.parent_path().string());
  for (const auto& root : roots) candidate->tree.MapPath("", root.string());
  const google::protobuf::FileDescriptor* descriptor = nullptr;
  if (file.extension() == ".desc") {
    std::ifstream input(file, std::ios::binary);
    google::protobuf::FileDescriptorSet files;
    if (!files.ParseFromIstream(&input) || files.file_size() == 0) throw std::runtime_error("Invalid RPC descriptor set");
    candidate->artifactPool = std::make_unique<google::protobuf::DescriptorPool>();
    // protoc emits imported files before their dependents and the requested root last.
    for (const auto& proto : files.file()) {
      descriptor = candidate->artifactPool->BuildFile(proto);
      if (!descriptor) throw std::runtime_error("Invalid RPC descriptor dependency");
    }
  } else {
    descriptor = candidate->importer.Import(file.filename().string());
    if (!descriptor) throw std::runtime_error(candidate->errors.toString());
  }
  std::unordered_set<const google::protobuf::FileDescriptor*>  visited;
  google::protobuf::FileDescriptorSet                          graph;
  std::function<void(const google::protobuf::FileDescriptor*)> append = [&](const auto* item) {
    if (!visited.insert(item).second) return;
    auto* proto = graph.add_file();
    item->CopyTo(proto);
    if (item == descriptor) proto->clear_name();
    for (int i = 0; i < item->service_count(); ++i) candidate->services_.push_back(item->service(i));
    for (int i = 0; i < item->dependency_count(); ++i) append(item->dependency(i));
  };
  append(descriptor);
  auto identity = graph.SerializeAsString();
  candidate->fingerprint_ = crc32_z(0, reinterpret_cast<const Bytef*>(identity.data()), identity.size());
  std::lock_guard lock(mutex);
  return schemas.try_emplace(std::move(identity), candidate).first->second;
}
FdrpcRegistry::Handle FdrpcRegistry::ResolveDevice(const std::string& product, uint32_t fingerprint) {
  if (product.empty() || product.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos)
    throw std::invalid_argument("Invalid schema product");
  std::vector<Path> roots;
  {
    std::lock_guard lock(mutex);
    roots = paths;
  }
  bool matched = false;
  std::string error;
  for (const auto* extension : {".desc", ".proto"}) {
    for (const auto& root : roots) {
      const auto file = root / (product + extension);
      std::error_code status;
      if (!std::filesystem::is_regular_file(file, status)) continue;
      try {
        const auto schema = Import(file, roots);
        if (schema->Fingerprint() == fingerprint) matched = true;
        else error = std::format("Schema fingerprint mismatch for {} (expected {:#010x}, found {:#010x})", file.string(), fingerprint, schema->Fingerprint());
      } catch (const std::exception& e) {
        if (error.empty()) error = e.what();
      }
    }
  }
  if (matched) return ResolveFingerprint(fingerprint);
  throw std::runtime_error(error.empty() ? "Schema missing: " + product : error);
}
FdrpcRegistry::Handle FdrpcRegistry::ResolveFingerprint(uint32_t fingerprint) {
  std::lock_guard lock(mutex);
  Handle result;
  for (const auto& entry : schemas) {
    if (entry.second->Fingerprint() != fingerprint) continue;
    if (result) throw std::runtime_error("Ambiguous RPC schema fingerprint");
    result = entry.second;
  }
  if (!result) throw std::runtime_error("Unknown RPC schema fingerprint");
  return result;
}
void FdrpcSession::Attach(FdrpcRegistry::Handle handle) {
  if (Busy()) throw std::logic_error("RPC in flight");
  if (!handle) throw std::invalid_argument("Missing schema");
  loading = {};
  direct  = {};
  callHdl = {};
  schema  = std::move(handle);
  err.clear();
}
void FdrpcSession::Prepare(const Method* method, const std::string& args) {
  if (Busy()) throw std::runtime_error("Conflict: RPC in flight");
  if (!schema || !method || std::ranges::find(schema->Services(), method->service()) == schema->Services().end()) throw std::invalid_argument("Unknown method");
  CallHandle pending;
  pending.desc = method;
  pending.arg  = schema->New(method->input_type());
  pending.ret  = schema->New(method->output_type());
  auto status  = google::protobuf::util::JsonStringToMessage(args, pending.arg.get());
  if (!status.ok()) throw std::invalid_argument("Invalid args: " + status.ToString());
  direct = std::move(pending);
}
uint32_t FdrpcSession::GetRpcId(const Method* method) { return method->options().GetExtension(Fdrpc::id); }
bool     FdrpcSession::Deserialize(Message* msg, const std::vector<uint8_t>& data) {
  if (data.size() > INT_MAX) return false;
  return msg->ParseFromArray(data.data(), static_cast<int>(data.size()));
}
void FdrpcSession::Finish(std::string status, std::string detail) {
  if (operations) operations->Finish(active->operation, status, detail);
  if (status != "ok") {
    if (dispatchErr.size() == 64) dispatchErr.erase(dispatchErr.begin());
    dispatchErr.push_back(status + " " + detail);
  }
  if (auto callback = std::move(active->completion)) callback(status == "ok" ? active->ret.get() : nullptr);
  active->complete = true;
  active           = nullptr;
}
void FdrpcSession::Cancel(std::string reason) {
  if (active) Finish("transport", reason);
}
void FdrpcSession::Update() {
  if (!Busy() && loading.valid() && loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    auto ready = std::move(loading);
    try {
      Attach(ready.get());
    } catch (const std::exception& e) { err = e.what(); }
  }
  if (active && Clock::now() >= active->deadline) Finish("timeout", active->desc->full_name());
}
bool FdrpcSession::Call(std::vector<uint8_t>& data, bool byName) {
  if (Busy()) return false;
  auto& call = byName ? direct : callHdl;
  if (!call.desc || !call.arg || !call.ret) return false;
  const auto id = GetRpcId(call.desc);
  if (operations) call.operation = operations->Begin("RPCTool", "invoke", call.desc->full_name());
  active = &call;
  if (!id || id > UINT16_MAX || call.arg->ByteSizeLong() > ABF_MAX_PAYLOAD - 4) {
    Finish("invalid", "RPC ID or payload size");
    return false;
  }
  if (operations) google::protobuf::util::MessageToJsonString(*call.arg, &operations->Parameters(call.operation));
  call.rid = ++nextRequest;
  data.resize(4 + call.arg->ByteSizeLong());
  data[0] = id;
  data[1] = id >> 8;
  data[2] = call.rid;
  data[3] = call.rid >> 8;
  if (!call.arg->SerializeToArray(data.data() + 4, static_cast<int>(data.size() - 4))) {
    Finish("invalid", "Cannot encode arguments");
    return false;
  }
  call.deadline = Clock::now() + timeout;
  call.complete = false;
  return true;
}
Rpc::RpcType FdrpcSession::Process(std::span<uint8_t> data) {
  if (!active || data.size() < 4) return Rpc::RpcType_None;
  auto word = [&](int offset) -> uint16_t { return data[offset] | (data[offset + 1] << 8); };
  auto type = Rpc::idRpcType(word(0));
  if (type == Rpc::RpcType_Err) {
    if (data.size() < 7 || word(2) != GetRpcId(active->desc) || word(4) != active->rid) return Rpc::RpcType_None;
    errHdl = {static_cast<uint16_t>(word(2)), active->rid, static_cast<Rpc::DispatchSts>(data[6])};
    Finish("device", Rpc::DispatchStsToString(errHdl.err));
  } else if (type == Rpc::RpcType_Call) {
    if (word(0) != GetRpcId(active->desc) || word(2) != active->rid) return Rpc::RpcType_None;
    std::string result;
    if (!active->ret->ParseFromArray(data.data() + 4, static_cast<int>(data.size() - 4)) ||
        !google::protobuf::util::MessageToJsonString(*active->ret, &result).ok())
      Finish("transport", "Invalid RPC reply");
    else {
      auto* field  = active->ret->GetDescriptor()->FindFieldByName("err");
      bool  failed = field && field->cpp_type() == Field::CPPTYPE_ENUM && active->ret->GetReflection()->GetEnumValue(*active->ret, field) != 0;
      Finish(failed ? "device" : "ok", result);
    }
  }
  return type;
}
