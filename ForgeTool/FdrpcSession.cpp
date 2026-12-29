#include "FdrpcSession.h"
#include "Abf.h"
#include <format>
#include <fstream>
#include <google/protobuf/struct.pb.h>
#include <google/protobuf/util/json_util.h>
#include <google/protobuf/util/message_differencer.h>
#include <zlib.h>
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
    std::ifstream                       input(file, std::ios::binary);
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
  auto identity           = graph.SerializeAsString();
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
  bool        matched = false;
  std::string error;
  for (const auto* extension : {".desc", ".proto"}) {
    for (const auto& root : roots) {
      const auto      file = root / (product + extension);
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
  Handle          result;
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
  DiscardRead();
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
namespace {
using google::protobuf::Descriptor;
using google::protobuf::Message;
bool Compatible(const Descriptor* source, const Descriptor* target, int depth = 0, bool partial = false) {
  if (source == target) return true;
  if (depth >= 32 || (!partial && source->field_count() != target->field_count()) || source->real_oneof_decl_count() || target->real_oneof_decl_count())
    return false;
  for (int i = 0; i < source->field_count(); ++i) {
    auto* field = source->field(i);
    auto* other = target->FindFieldByName(field->name());
    if (!other || field->type() != other->type() || field->label() != other->label() || field->has_presence() != other->has_presence() ||
        field->enum_type() != other->enum_type() || field->is_map() || other->is_map() || field->has_default_value() || other->has_default_value())
      return false;
    if (field->message_type() && !Compatible(field->message_type(), other->message_type(), depth + 1)) return false;
  }
  return true;
}
void Populate(const Message& source, Message* target) {
  if (source.GetDescriptor() == target->GetDescriptor()) {
    target->CopyFrom(source);
    return;
  }
  auto*                                                 in  = source.GetReflection();
  auto*                                                 out = target->GetReflection();
  std::vector<const google::protobuf::FieldDescriptor*> fields;
  in->ListFields(source, &fields);
  for (auto* field : fields) {
    auto*      other    = target->GetDescriptor()->FindFieldByName(field->name());
    const bool repeated = field->is_repeated();
    const int  count    = repeated ? in->FieldSize(source, field) : 1;
    for (int i = 0; i < count; ++i) {
      if (field->message_type()) {
        Populate(repeated ? in->GetRepeatedMessage(source, field, i) : in->GetMessage(source, field),
                 repeated ? out->AddMessage(target, other) : out->MutableMessage(target, other));
        continue;
      }
      switch (field->cpp_type()) {
      case google::protobuf::FieldDescriptor::CPPTYPE_INT32:
        if (repeated) out->AddInt32(target, other, in->GetRepeatedInt32(source, field, i));
        else out->SetInt32(target, other, in->GetInt32(source, field));
        break;
      case google::protobuf::FieldDescriptor::CPPTYPE_INT64:
        if (repeated) out->AddInt64(target, other, in->GetRepeatedInt64(source, field, i));
        else out->SetInt64(target, other, in->GetInt64(source, field));
        break;
      case google::protobuf::FieldDescriptor::CPPTYPE_UINT32:
        if (repeated) out->AddUInt32(target, other, in->GetRepeatedUInt32(source, field, i));
        else out->SetUInt32(target, other, in->GetUInt32(source, field));
        break;
      case google::protobuf::FieldDescriptor::CPPTYPE_UINT64:
        if (repeated) out->AddUInt64(target, other, in->GetRepeatedUInt64(source, field, i));
        else out->SetUInt64(target, other, in->GetUInt64(source, field));
        break;
      case google::protobuf::FieldDescriptor::CPPTYPE_FLOAT:
        if (repeated) out->AddFloat(target, other, in->GetRepeatedFloat(source, field, i));
        else out->SetFloat(target, other, in->GetFloat(source, field));
        break;
      case google::protobuf::FieldDescriptor::CPPTYPE_DOUBLE:
        if (repeated) out->AddDouble(target, other, in->GetRepeatedDouble(source, field, i));
        else out->SetDouble(target, other, in->GetDouble(source, field));
        break;
      case google::protobuf::FieldDescriptor::CPPTYPE_BOOL:
        if (repeated) out->AddBool(target, other, in->GetRepeatedBool(source, field, i));
        else out->SetBool(target, other, in->GetBool(source, field));
        break;
      case google::protobuf::FieldDescriptor::CPPTYPE_STRING:
        if (repeated) out->AddString(target, other, in->GetRepeatedString(source, field, i));
        else out->SetString(target, other, in->GetString(source, field));
        break;
      case google::protobuf::FieldDescriptor::CPPTYPE_ENUM:
        if (repeated) out->AddEnumValue(target, other, in->GetRepeatedEnumValue(source, field, i));
        else out->SetEnumValue(target, other, in->GetEnumValue(source, field));
        break;
      case google::protobuf::FieldDescriptor::CPPTYPE_MESSAGE: break;
      }
    }
  }
}
std::vector<const FdrpcSession::Field*> IdentityFields(const Message& args, const Descriptor* target, const Descriptor* reply = nullptr) {
  std::vector<const FdrpcSession::Field*> fields;
  for (int i = 0; i < args.GetDescriptor()->field_count(); ++i) {
    const auto& name = args.GetDescriptor()->field(i)->name();
    if (!reply || reply->FindFieldByName(name)) fields.push_back(target->FindFieldByName(name));
  }
  return fields;
}
} // namespace
const FdrpcSession::Method* FdrpcSession::Getter(const Method* setter) {
  if (!setter || !setter->name().starts_with("Set") || setter->name().size() == 3) return nullptr;
  auto* getter = setter->service()->FindMethodByName("Get" + setter->name().substr(3));
  if (!getter || !setter->input_type()->field_count() || getter->client_streaming() || getter->server_streaming() || setter->client_streaming() ||
      setter->server_streaming() || !GetRpcId(getter) || !GetRpcId(setter) || GetRpcId(getter) == GetRpcId(setter))
    return nullptr;
  auto* args   = getter->input_type();
  auto* reply  = getter->output_type();
  auto* target = setter->input_type();
  if (!args->field_count()) return Compatible(reply, target) ? getter : nullptr;
  if (args->real_oneof_decl_count() || reply->real_oneof_decl_count() || target->real_oneof_decl_count() || !Compatible(args, target, 0, true) ||
      !Compatible(reply, target, 0, true))
    return nullptr;
  for (int i = 0; i < target->field_count(); ++i) {
    const auto& name = target->field(i)->name();
    if (!args->FindFieldByName(name) && !reply->FindFieldByName(name)) return nullptr;
  }
  return getter;
}
void FdrpcSession::DiscardRead() {
  callHdl.completion = {};
  getterArgs.reset();
  submitted.reset();
}
void FdrpcSession::SelectRead(const Method* setter) {
  DiscardRead();
  if (auto* getter = Getter(setter)) getterArgs = schema->New(getter->input_type());
}
bool FdrpcSession::ReadReady(const Method* setter) {
  if (!getterArgs) return false;
  const auto* snapshot = submitted.get();
  if (callHdl.completion) snapshot = callHdl.arg.get();
  if (snapshot && !google::protobuf::util::MessageDifferencer::Equals(*snapshot, *getterArgs)) {
    callHdl.completion = {};
    submitted.reset();
  }
  return submitted && callHdl.desc == setter;
}
std::unique_ptr<FdrpcSession::Message> FdrpcSession::MapRead(const Method* setter, const Message& args, const Message& reply) {
  auto request = schema->New(setter->input_type());
  Populate(reply, request.get());
  if (args.GetDescriptor()->field_count()) {
    auto identity = schema->New(setter->input_type());
    Populate(args, identity.get());
    auto                                       overlap = IdentityFields(args, request->GetDescriptor(), reply.GetDescriptor());
    google::protobuf::util::MessageDifferencer compare;
    if (!overlap.empty() && !compare.CompareWithFields(*identity, *request, overlap, overlap)) { return nullptr; }
    for (auto* field : overlap) request->GetReflection()->ClearField(request.get(), field);
    request->MergeFrom(*identity);
  }
  return request;
}
void FdrpcSession::PrepareUpdate(const Method* setter, const std::string& args, const std::string& changes, std::function<void(std::string)> ready) {
  auto* getter = Getter(setter);
  if (!getter) throw std::invalid_argument("Unavailable RMW getter");
  Prepare(getter, args);
  auto patch  = schema->New(setter->input_type());
  auto status = google::protobuf::util::JsonStringToMessage(changes, patch.get());
  if (!status.ok()) throw std::invalid_argument("Invalid changes: " + status.ToString());
  google::protobuf::Struct fields;
  if (!google::protobuf::util::JsonStringToMessage(changes, &fields).ok()) throw std::invalid_argument("Invalid changes");
  std::vector<const Field*> modified;
  for (const auto& [name, value] : fields.fields()) {
    auto* field = setter->input_type()->FindFieldByName(name);
    if (!field || value.has_null_value() || direct.arg->GetDescriptor()->FindFieldByName(name))
      throw std::invalid_argument("Invalid or identity field " + name);
    modified.push_back(field);
  }
  direct.completion = [this, setter, modified = std::move(modified), patch = std::shared_ptr<Message>(std::move(patch)),
                       ready = std::move(ready)](const Message* reply) {
    if (!reply) return ready("Getter failed");
    auto request = MapRead(setter, *direct.arg, *reply);
    if (!request) return ready("Getter arguments disagree with reply");
    request->GetReflection()->SwapFields(request.get(), patch.get(), modified);
    direct.arg  = std::move(request);
    direct.ret  = schema->New(setter->output_type());
    direct.desc = setter;
    ready({});
  };
}
void FdrpcSession::PrepareRead(const Method* setter) {
  auto* getter = Getter(setter);
  if (Busy() || !getter) throw std::invalid_argument("Unavailable RMW getter");
  if (!getterArgs || getterArgs->GetDescriptor() != getter->input_type()) SelectRead(setter);
  submitted.reset();
  callHdl.arg = schema->New(getter->input_type());
  callHdl.arg->CopyFrom(*getterArgs);
  callHdl.ret        = schema->New(getter->output_type());
  callHdl.desc       = getter;
  callHdl.completion = [this, setter](const Message* reply) {
    if (!reply || !google::protobuf::util::MessageDifferencer::Equals(*callHdl.arg, *getterArgs)) return;
    auto request = MapRead(setter, *callHdl.arg, *reply);
    if (!request) {
      if (dispatchErr.size() == 64) dispatchErr.erase(dispatchErr.begin());
      dispatchErr.push_back("invalid " + setter->full_name() + ": getter arguments disagree with reply");
      return;
    }
    submitted    = std::move(callHdl.arg);
    callHdl.arg  = std::move(request);
    callHdl.ret  = schema->New(setter->output_type());
    callHdl.desc = setter;
  };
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
  if (!byName && getterArgs && !call.completion) {
    if (!ReadReady(call.desc)) return false;
    if (submitted->GetDescriptor()->field_count()) {
      auto identity = schema->New(call.desc->input_type());
      Populate(*submitted, identity.get());
      auto                                       fields = IdentityFields(*submitted, identity->GetDescriptor());
      google::protobuf::util::MessageDifferencer compare;
      if (!compare.CompareWithFields(*identity, *call.arg, fields, fields)) return false;
    }
  }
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
