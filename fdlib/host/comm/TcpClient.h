#pragma once
#include "IComm.h"
#include <asio.hpp>
#include <cstdint>
#include <iostream>
#include <queue>
#include <string>
#include <thread>
using asio::ip::tcp;
class TcpClient : public IComm, public std::enable_shared_from_this<TcpClient> {
private:
  static inline asio::io_context        io_context_;
  static inline auto                    work_guard_ = asio::make_work_guard(io_context_);
  static inline std::thread             io_thread;
  tcp::socket                           socket_;
  std::string                           host_;
  uint16_t                              port_;
  std::deque<std::vector<uint8_t>>      tx_queue_;
  bool                                  writing_    = false;
  // The UI owns the registry. Pending Asio handlers retain their client until completion.
  static inline std::vector<std::shared_ptr<TcpClient>> connections;
  void startWrite() {
    if (tx_queue_.empty() || !socket_.is_open()) return;
    writing_ = true;
    asio::async_write(socket_, asio::buffer(tx_queue_.front()), [this, self = shared_from_this()](const asio::error_code& ec, std::size_t) {
      writing_ = false;
      if (ec) {
        // Handle disconnection / transmission error
        tx_queue_.clear();
        return;
      }
      tx_queue_.pop_front();
      startWrite();
    });
  }
  TcpClient() : socket_(io_context_) {}
public:
  static bool Init() {
    io_context_.restart();
    io_thread = std::thread([]() { io_context_.run(); });
    return true;
  }
  static bool DeInit() {
    while (!connections.empty()) Disconnect(connections.back());
    work_guard_.reset();
    if (io_thread.joinable()) io_thread.join();
    return true;
  }
  static std::shared_ptr<TcpClient> Connect(const std::string& host, uint16_t port, std::string& error, size_t rx_buf_kb = 1024, size_t tx_buf_kb = 1024) {
    auto existing = FindConnection(host, port);
    if (existing) return existing;
    asio::error_code ec;
    auto             client = std::shared_ptr<TcpClient>(new TcpClient);
    tcp::resolver    resolver(io_context_);
    do {
      auto endpoints = resolver.resolve(host, std::to_string(port), ec);
      if (ec) break;
      asio::connect(client->socket_, endpoints, ec);
      if (ec) break;
      client->socket_.set_option(asio::socket_base::send_buffer_size(tx_buf_kb * 1024), ec);
      if (ec) break;
      client->socket_.set_option(asio::socket_base::receive_buffer_size(rx_buf_kb * 1024), ec);
      if (ec) break;
      client->socket_.non_blocking(true, ec);
    } while (0);
    if (ec) {
      error = ec.message();
      return nullptr;
    }
    // if we reach here , all went great
    client->host_ = host;
    client->port_ = port;
    connections.push_back(client);
    return client;
  }
  void getAddress(std::string& host, uint16_t& port) {
    host = host_;
    port = port_;
  }
  static std::shared_ptr<TcpClient> FindConnection(const std::string& host, uint16_t port) {
    auto it = std::find_if(connections.begin(), connections.end(), [&](const auto& client) { return client->host_ == host && client->port_ == port; });
    return it != connections.end() ? *it : nullptr;
  }
  static void Disconnect(std::shared_ptr<TcpClient> client) {
    if (!std::erase(connections, client)) return;
    client->NotifyDisconnect();
    // Serialize close with write initiation and completion on the I/O thread.
    asio::post(io_context_, [client] {
      asio::error_code ec;
      client->socket_.close(ec);
    });
  }
  bool Write(std::span<const uint8_t> data) override {
    if (DisconnectFlag()->load()) return false;
    if (data.empty()) return true;
    std::vector<uint8_t> buffer(data.begin(), data.end());
    asio::post(io_context_, [this, self = shared_from_this(), buffer = std::move(buffer)]() mutable {
      tx_queue_.push_back(std::move(buffer));
      if (!writing_) startWrite();
    });
    return true;
  }
  size_t Read(std::span<uint8_t> data) override {
    if (data.empty() || DisconnectFlag()->load()) return 0;
    asio::error_code ec;
    auto n = socket_.read_some(asio::buffer(data.data(), data.size()), ec);
    if (ec && ec != asio::error::would_block && ec != asio::error::try_again) {
      Disconnect(shared_from_this());
      return 0;
    }
    return n;
  }
  size_t Available() const override {
    if (DisconnectFlag()->load()) return 0;
    asio::error_code ec;
    return socket_.available(ec);
  }
  static const auto& GetConnections() { return connections; }
};
