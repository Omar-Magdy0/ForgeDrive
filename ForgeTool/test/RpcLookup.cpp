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
int main(int argc, char** argv) {
  if (argc == 2) {
    FdrpcRegistry registry;
    const auto directory = fs::temp_directory_path() / ("forge-device-" + std::to_string(getpid()));
    assert(fs::create_directory(directory));
    const auto artifact = directory / "Fdmc.desc";
    fs::copy_file(argv[1], artifact);
    registry.SetPaths({directory});
    auto application = registry.Load(argv[1]);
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
