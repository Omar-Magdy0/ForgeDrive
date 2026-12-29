#include "../FdrpcSession.h"
#include <barrier>
#include <cassert>
#include <fstream>
#include <google/protobuf/descriptor.pb.h>
#include <thread>
#include <unistd.h>
namespace fs = std::filesystem;
void CheckBootstrap() {
  FdrpcRegistry registry;
  registry.SetPaths({"fdlib/middleware/generated", "fdlib/middleware/FdDev", "fdlib/middleware/Fdrpc", "/usr/include"});
  auto schema = registry.Resolve("FdDev.desc");
  assert(schema == registry.Resolve("FdDev.proto"));
  assert(schema == registry.ResolveFingerprint(schema->Fingerprint()));
  FdrpcSession session;
  session.Attach(schema);
  session.Prepare(session.Search("GetDeviceInfo", true).at(0), "{}");
  std::vector<uint8_t> bytes;
  assert(session.Call(bytes, true));
  assert(bytes.size() == 4 && bytes[0] == 0x60 && bytes[1] == 0x1f);
  bool completed = false;
  session.OnReply([&](const auto* reply) {
    assert(reply && reply->GetDescriptor()->full_name() == "fddev.v1.DeviceInfo");
    completed = true;
  });
  bytes.insert(bytes.end(), {0x22, 3, 'M', 'C', '1'});
  session.Process(bytes);
  assert(completed);
}
void CheckSessions() {
  auto dir = fs::temp_directory_path() / ("forge-rpc-" + std::to_string(getpid()));
  assert(fs::create_directory(dir));
  auto write = [&](std::string root, int id) {
    fs::create_directory(dir / root);
    std::ofstream(dir / root / "test.proto") << R"(syntax="proto3";
import "Fdrpc.proto";
message Value { int32 value = 1; }
service Test { rpc Read(Value) returns (Value) { option (Fdrpc.id) = )"
                                             << id << "; } }";
  };
  write("first", 13);
  write("copy", 13);
  write("second", 14);
  std::ofstream(dir / "bad.proto") << "invalid";
  FdrpcRegistry::Handle shared;
  {
    FdrpcRegistry registry;
    registry.SetPaths({dir / "first", dir / "second", dir, "fdlib/middleware/Fdrpc", "/usr/include"});
    for (auto name : {"missing.proto", "bad.proto"}) {
      try {
        registry.Resolve(name);
        assert(false);
      } catch (const std::runtime_error&) {}
    }
    std::barrier start(2);
    auto         resolve = [&] {
      start.arrive_and_wait();
      return registry.Resolve("test.proto");
    };
    auto other = std::async(std::launch::async, resolve);
    shared     = resolve();
    assert(shared == other.get());
    assert(shared == registry.Load(dir / "copy/test.proto"));
    fs::rename(dir / "copy/test.proto", dir / "copy/renamed.proto");
    assert(shared == registry.Load(dir / "copy/renamed.proto"));
    auto second = registry.Load(dir / "second/test.proto");
    assert(second != shared);
    assert(second->Fingerprint() != shared->Fingerprint());
    assert(registry.ResolveFingerprint(shared->Fingerprint()) == shared);
    registry.SetPaths({dir / "second", "fdlib/middleware/Fdrpc", "/usr/include"});
    assert(registry.Resolve("test.proto") == second);
    // Distinct descriptor graphs with the same CRC-32.
    std::ofstream(dir / "one.proto") << R"(syntax="proto3"; message Value29f12a80dfbfad52 {})";
    std::ofstream(dir / "two.proto") << R"(syntax="proto3"; message Value8bd0a2b69a1daeb8 {})";
    auto one = registry.Load(dir / "one.proto");
    auto two = registry.Load(dir / "two.proto");
    assert(one != two && one->Fingerprint() == two->Fingerprint());
    fs::copy_file(dir / "one.proto", dir / "first/Collision.proto");
    fs::copy_file(dir / "two.proto", dir / "second/Collision.proto");
    FdrpcRegistry artifacts;
    artifacts.SetPaths({dir / "first", dir / "second"});
    try {
      artifacts.ResolveDevice("Collision", one->Fingerprint());
      assert(false);
    } catch (const std::runtime_error& error) { assert(std::string_view(error.what()).starts_with("Ambiguous")); }
    try {
      registry.ResolveFingerprint(one->Fingerprint());
      assert(false);
    } catch (const std::runtime_error& error) { assert(std::string_view(error.what()).starts_with("Ambiguous")); }
  }
  std::barrier inFlight(2);
  auto         invoke = [&](int value) {
    FdrpcSession session;
    session.Attach(shared);
    auto method = session.Search("Read", true).at(0);
    session.Prepare(method, R"({"value":)" + std::to_string(value) + "}");
    bool completed = false;
    session.OnReply([&](const auto* reply) {
      completed = true;
      if (value == 1) assert(!reply);
      else assert(reply && reply->GetReflection()->GetInt32(*reply, reply->GetDescriptor()->field(0)) == value);
    });
    if (value == 1) session.timeout = std::chrono::milliseconds(0);
    std::vector<uint8_t> bytes;
    assert(session.Call(bytes, true));
    assert(bytes[0] == 13 && bytes[2] == 1 && bytes[5] == value);
    inFlight.arrive_and_wait();
    if (value == 1) session.Update();
    else {
      bytes[2] = 2;
      session.Process(bytes);
      assert(session.Busy());
      bytes[2] = 1;
      session.Process(bytes);
    }
    assert(completed && !session.Busy());
    session.Prepare(method, "{}");
    assert(session.Call(bytes, true));
    session.Cancel("Disconnected");
    assert(!session.Busy());
  };
  std::jthread peer(invoke, 1);
  invoke(2);
  peer.join();
  fs::remove_all(dir);
}
void CheckRmw() {
  auto path = fs::temp_directory_path() / ("rmw-" + std::to_string(getpid()) + ".proto");
  std::ofstream(path) << R"(syntax="proto3";
import "Fdrpc.proto";
message A { int32 value = 1; }
message B { int32 value = 3; }
message Source { repeated A items = 1; }
message Target { repeated B items = 2; }
message Key { int32 id = 1; }
message ConfigRequest { int32 id = 4; repeated B items = 2; }
message Echo { int32 id = 3; repeated A items = 1; }
service Config {
  rpc GetData(Fdrpc.Empty) returns (Source) { option (Fdrpc.id) = 101; }
  rpc SetData(Target) returns (Fdrpc.Empty) { option (Fdrpc.id) = 102; }
  rpc GetSame(Fdrpc.Empty) returns (A) { option (Fdrpc.id) = 103; }
  rpc SetSame(A) returns (Fdrpc.Empty) { option (Fdrpc.id) = 104; }
  rpc GetBad(Fdrpc.Empty) returns (Source) { option (Fdrpc.id) = 105; }
  rpc SetBad(A) returns (Fdrpc.Empty) { option (Fdrpc.id) = 106; }
  rpc GetSplit(Key) returns (Source) { option (Fdrpc.id) = 110; }
  rpc SetSplit(ConfigRequest) returns (Fdrpc.Empty) { option (Fdrpc.id) = 111; }
  rpc GetEcho(Key) returns (Echo) { option (Fdrpc.id) = 112; }
  rpc SetEcho(ConfigRequest) returns (Fdrpc.Empty) { option (Fdrpc.id) = 113; }
  rpc GetMissing(Key) returns (Key) { option (Fdrpc.id) = 114; }
  rpc SetMissing(ConfigRequest) returns (Fdrpc.Empty) { option (Fdrpc.id) = 115; }
  rpc GetIndexed(A) returns (A) { option (Fdrpc.id) = 107; }
  rpc SetIndexed(A) returns (Fdrpc.Empty) { option (Fdrpc.id) = 108; }
}
service Other {
  rpc SetData(Target) returns (Fdrpc.Empty) { option (Fdrpc.id) = 109; }
}
)";
  FdrpcRegistry registry;
  registry.SetPaths({"fdlib/middleware/Fdrpc", "/usr/include"});
  FdrpcSession session;
  session.Attach(registry.Load(path));
  fs::remove(path);
  auto method = [&](const char* name) { return session.Search(name, true).at(0); };
  auto* setter = method("Config.SetData");
  assert(session.Getter(setter) == method("GetData"));
  assert(session.Getter(method("SetSame")));
  assert(session.Getter(method("SetIndexed")));
  assert(!session.Getter(method("SetMissing")));
  assert(!session.Getter(method("SetBad")));
  assert(!session.Getter(method("Other.SetData")));
  std::vector<uint8_t> bytes;
  auto read = [&] {
    session.PrepareRead(setter);
    assert(session.Call(bytes) && bytes.size() == 4 && bytes[0] == 101);
    bytes.insert(bytes.end(), {10, 2, 8, 42});
  };
  read();
  session.DiscardRead();
  session.Process(bytes);
  assert(session.callHdl.desc != setter);
  read();
  session.Cancel("disconnect");
  assert(session.callHdl.desc != setter);
  read();
  session.Process(bytes);
  assert(!session.Busy() && session.callHdl.desc == setter);
  assert(session.callHdl.arg->SerializeAsString() == std::string("\x12\x02\x18\x2a", 4));
  assert(session.Call(bytes) && bytes[0] == 102);
  session.Process(bytes);
  auto* split = method("SetSplit");
  auto* echo = method("SetEcho");
  assert(session.Getter(split) == method("GetSplit"));
  assert(session.Getter(echo) == method("GetEcho"));
  auto setId = [](auto* msg, int id) {
    msg->GetReflection()->SetInt32(msg, msg->GetDescriptor()->FindFieldByName("id"), id);
  };
  auto begin = [&](const auto* pair) {
    session.SelectRead(pair);
    setId(session.GetterArgs(), 7);
    assert(!session.ReadReady(pair));
    session.PrepareRead(pair);
    assert(session.Call(bytes) && bytes.size() == 6 && bytes[4] == 8 && bytes[5] == 7);
    bytes.resize(4);
    bytes.insert(bytes.end(), {10, 2, 8, 42});
  };
  begin(split);
  session.Process(bytes);
  assert(session.ReadReady(split));
  assert(session.callHdl.arg->SerializeAsString() == std::string("\x12\x02\x18\x2a\x20\x07", 6));
  setId(session.GetterArgs(), 8);
  assert(!session.ReadReady(split) && !session.Call(bytes));
  setId(session.GetterArgs(), 7);
  assert(!session.ReadReady(split));
  begin(split);
  setId(session.GetterArgs(), 8);
  session.Process(bytes);
  assert(!session.ReadReady(split) && session.callHdl.desc != split);
  begin(split);
  setId(session.GetterArgs(), 8);
  assert(!session.ReadReady(split));
  setId(session.GetterArgs(), 7);
  session.Process(bytes);
  assert(!session.ReadReady(split));
  begin(echo);
  bytes.insert(bytes.end(), {24, 8});
  session.Process(bytes);
  assert(!session.ReadReady(echo) && session.dispatchErr.back().contains("disagree"));
  begin(echo);
  bytes.insert(bytes.end(), {24, 7});
  session.Process(bytes);
  assert(session.ReadReady(echo));
  setId(session.callHdl.arg.get(), 8);
  assert(!session.Call(bytes));
  setId(session.callHdl.arg.get(), 7);
  assert(session.Call(bytes) && bytes[0] == 113);
  session.Process(bytes);
}

int main(int argc, char** argv) {
  if (argc == 2) {
    FdrpcRegistry registry;
    const auto directory = fs::temp_directory_path() / ("forge-device-" + std::to_string(getpid()));
    assert(fs::create_directory(directory));
    const auto artifact = directory / "Fdmc.desc";
    fs::copy_file(argv[1], artifact);
    registry.SetPaths({directory});
    auto application = registry.Load(argv[1]);
    FdrpcSession inspector;
    inspector.Attach(application);
    assert(inspector.Getter(inspector.Search("SetModel", true).at(0)));
    assert(!inspector.Getter(inspector.Search("SetPid", true).at(0)));
    const auto fingerprint = application->Fingerprint();
    assert(application == registry.ResolveDevice("Fdmc", fingerprint));
    assert(application == registry.ResolveFingerprint(fingerprint));
    registry.SetPaths({"ForgeDriveMC/Fdmc", "fdlib/middleware/Fdrpc", "fdlib/middleware/Daq", "fdlib/middleware/FdDev", "/usr/include"});
    assert(application == registry.ResolveDevice("Fdmc", fingerprint));
    assert(application == registry.Resolve("Fdmc.proto"));
    fs::copy_file("fdlib/middleware/generated/FdDev.desc", artifact, fs::copy_options::overwrite_existing);
    registry.SetPaths({directory, "ForgeDriveMC/Fdmc", "fdlib/middleware/Fdrpc", "fdlib/middleware/Daq", "fdlib/middleware/FdDev", "/usr/include"});
    assert(application == registry.ResolveDevice("Fdmc", fingerprint));
    registry.SetPaths({directory, fs::path(argv[1]).parent_path()});
    assert(application == registry.ResolveDevice("Fdmc", fingerprint));
    registry.SetPaths({directory});
    for (const auto* product : {"Fdmc", "Other"}) {
      try {
        registry.ResolveDevice(product, fingerprint);
        assert(false);
      } catch (const std::runtime_error& error) {
        assert(std::string_view(error.what()).starts_with(product == std::string_view("Fdmc") ? "Schema fingerprint mismatch" : "Schema missing"));
      }
    }
    fs::remove_all(directory);
  }
  CheckSessions();
  CheckBootstrap();
  CheckRmw();
  google::protobuf::FileDescriptorProto file;
  file.set_name("test.proto");
  file.set_package("Test");
  file.add_message_type()->set_name("Empty");
  for (auto name : {"Second", "First"}) {
    auto* service = file.add_service();
    service->set_name(name);
    auto* method = service->add_method();
    method->set_name("Read");
    method->set_input_type(".Test.Empty");
    method->set_output_type(".Test.Empty");
  }
  google::protobuf::DescriptorPool pool;
  auto*                            descriptor = pool.BuildFile(file);
  assert(descriptor);
  const google::protobuf::ServiceDescriptor* services[]{descriptor->service(0), descriptor->service(1)};
  const auto                                 matches = FdrpcSession::FindRpcMethods(services, "Read", true);
  assert(matches.size() == 2);
  assert(matches.front()->full_name() == "Test.First.Read");
  assert(FdrpcSession::FindRpcMethods(services, "ea", false) == matches);
  assert(FdrpcSession::FindRpcMethods(services, "First.Read", true).front() == matches.front());
  assert(FdrpcSession::FindRpcMethods(services, "Test.Second.Read", true).front() == matches.back());
  assert(FdrpcSession::FindRpcMethods(services, "Missing", true).empty());
}
