#include "../FdrpcSession.h"
#include <barrier>
#include <cassert>
#include <fstream>
#include <google/protobuf/descriptor.pb.h>
#include <thread>
#include <unistd.h>
namespace fs = std::filesystem;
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
    registry.SetPaths({dir / "second", "fdlib/middleware/Fdrpc", "/usr/include"});
    assert(registry.Resolve("test.proto") == second);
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
int main() {
  CheckSessions();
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
