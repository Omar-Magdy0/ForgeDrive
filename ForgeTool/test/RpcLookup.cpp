#include "../FdrpcTool.h"
#include <cassert>
#include <google/protobuf/descriptor.pb.h>
int main() {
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
  const auto                                 matches = FdrpcTool::FindRpcMethods(services, "Read", true);
  assert(matches.size() == 2);
  assert(matches.front()->full_name() == "Test.First.Read");
  assert(FdrpcTool::FindRpcMethods(services, "ea", false) == matches);
  assert(FdrpcTool::FindRpcMethods(services, "First.Read", true).front() == matches.front());
  assert(FdrpcTool::FindRpcMethods(services, "Test.Second.Read", true).front() == matches.back());
  assert(FdrpcTool::FindRpcMethods(services, "Missing", true).empty());
}
