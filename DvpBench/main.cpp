#include "Session.h"
#include "TcpClient.h"
#include "Usbxch.h"
#include <charconv>
#include <fstream>
#include <poll.h>
#include <unistd.h>
namespace {
struct Options {
  std::string transport = "tcp", host = "127.0.0.1", serial, xml = "junit.xml";
  uint16_t    port = 5001;
};
Options Parse(int argc, char** argv) {
  Options options;
  for (int i = 1; i < argc; ++i) {
    std::string key = argv[i];
    if (++i == argc) throw std::runtime_error("Missing argument for " + key);
    std::string value = argv[i];
    if (key == "--host") options.host = value;
    else if (key == "--transport") options.transport = value;
    else if (key == "--serial") options.serial = value;
    else if (key == "--xml") options.xml = value;
    else if (key == "--port") {
      auto end    = value.data() + value.size();
      auto parsed = std::from_chars(value.data(), end, options.port);
      if (parsed.ec != std::errc{} || parsed.ptr != end || !options.port) throw std::runtime_error("Invalid port");
    } else throw std::runtime_error("Unknown argument " + key);
  }
  return options;
}
class Connection {
  std::shared_ptr<TcpClient>              tcpClient;
  Usbxch*                                 usb = nullptr;
  std::shared_ptr<const std::atomic_bool> disconnected;
  bool                                    usbInit = false;
public:
  ~Connection() {
    if (usbInit) Usbxch::DeInit();
    else if (tcpClient) TcpClient::DeInit();
  }
  void Open(const Options& options) {
    std::string error;
    if (options.transport == "tcp") {
      tcpClient = TcpClient::Connect(options.host, options.port, error);
      if (!tcpClient) throw std::runtime_error(error);
      TcpClient::Init();
      disconnected = tcpClient->DisconnectFlag();
      return;
    }
    if (options.transport != "usbxch" || options.serial.empty()) throw std::runtime_error("Use tcp or usbxch with --serial");
    usbInit = Usbxch::Init(100);
    if (!usbInit) throw std::runtime_error("Usbxch initialization failed");
    for (const auto& device : Usbxch::GetDiscoveredDevices()) {
      if (device.serialNumber != options.serial) continue;
      if (usb) throw std::runtime_error("Ambiguous serial number");
      usb = Usbxch::Connect(device, error, &disconnected);
      if (!usb) throw std::runtime_error(error);
    }
    if (!usb) throw std::runtime_error("USB device not found");
  }
  void Access(const std::function<bool(IComm&)>& operation) {
    if (disconnected->load() || !(usb ? Usbxch::WithConnection(usb, operation) : operation(*tcpClient)) || disconnected->load())
      throw std::runtime_error("Transport disconnected");
  }
};
void Run(Session& session, Connection& connection) {
  std::string dut, input;
  pollfd      consumer{STDIN_FILENO, POLLIN, 0};
  auto        deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  auto        feed     = [&](std::string& buffer, char byte, bool external) {
    if (byte != '\n') {
      if (buffer.size() >= 63) throw std::runtime_error("Oversized line");
      buffer += byte;
      return;
    }
    if (buffer.ends_with('\r')) buffer.pop_back();
    if (!std::ranges::all_of(buffer, [](unsigned char c) { return c >= 32 && c < 127; })) throw std::runtime_error("Invalid ASCII line");
    std::cerr << (external ? "stdin: " : "DUT: ") << buffer << '\n';
    if (!external) std::cout << buffer << std::endl;
    session.Receive(buffer, external);
    buffer.clear();
    deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  };
  session.Start();
  while (!session.Done()) {
    uint8_t bytes[256];
    size_t  length = 0;
    connection.Access([&](IComm& comm) {
      length = comm.Read(bytes);
      return true;
    });
    for (size_t i = 0; i < length; ++i) feed(dut, bytes[i], false);
    if (session.Done()) break;
    if (poll(&consumer, 1, length ? 0 : 2) < 0) throw std::runtime_error("stdin poll failed");
    if (consumer.revents) {
      auto n = read(STDIN_FILENO, bytes, sizeof(bytes));
      if (n < 0) throw std::runtime_error("stdin read failed");
      if (!n) {
        consumer.fd = -1;
        if (!input.empty()) throw std::runtime_error("Incomplete stdin line");
      }
      for (ssize_t i = 0; i < n; ++i) feed(input, bytes[i], true);
    }
    if (std::chrono::steady_clock::now() >= deadline) throw std::runtime_error("Timeout waiting for DUT or missing reports");
  }
}
} // namespace
int main(int argc, char** argv) {
  Options    options;
  Connection connection;
  Session    session([&](std::string line) {
    std::cerr << "DvpBench: " << line << '\n';
    line += '\n';
    connection.Access([&](IComm& comm) { return comm.Write({reinterpret_cast<const uint8_t*>(line.data()), line.size()}); });
  });
  try {
    options = Parse(argc, argv);
    connection.Open(options);
    Run(session, connection);
  } catch (const std::exception& ex) { session.Fail(ex.what()); }
  std::ofstream xml(options.xml);
  xml << session.Xml();
  xml.close();
  if (!xml) {
    std::cerr << "Cannot write " << options.xml << '\n';
    return 2;
  }
  if (session.Result()) std::cerr << "Verification failed. See " << options.xml << '\n';
  return session.Result();
}
