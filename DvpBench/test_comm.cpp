#include "TcpClient.h"
#include <barrier>
#include <cassert>
int main() {
  asio::io_context context;
  tcp::acceptor listener(context, {asio::ip::address_v4::loopback(), 0});
  for (int cycle = 0; cycle < 8; ++cycle) {
    std::string error;
    auto client = TcpClient::Connect("127.0.0.1", listener.local_endpoint().port(), error);
    assert(client);
    auto peer = listener.accept();
    TcpClient::Init();
    const uint8_t byte = 42;
    client->Write({&byte, 1});
    uint8_t received;
    asio::read(peer, asio::buffer(&received, 1));
    assert(received == byte);
    std::barrier start(2);
    std::thread reader([&] {
      start.arrive_and_wait();
      for (int i = 0; i < 128; ++i) {
        client->Available();
        client->Read({&received, 1});
      }
    });
    std::vector<uint8_t> payload(4 << 20);
    client->Write(payload);
    start.arrive_and_wait();
    TcpClient::Disconnect(client);
    reader.join();
    TcpClient::DeInit();
    assert(client->DisconnectFlag()->load());
    assert(!client->Write(payload));
  }
}
