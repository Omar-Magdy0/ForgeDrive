#pragma once
#include "IComm.h"
#include <algorithm>
#include <asio.hpp>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <optional>
#include <queue>
#include <string>
#include <thread>
using asio::ip::tcp;
class TcpClient : public IComm, public std::enable_shared_from_this<TcpClient> {
private:
  static inline asio::io_context        io_context_;
  static inline std::optional<asio::executor_work_guard<asio::io_context::executor_type>> work_guard_;
  static inline std::mutex registry_mutex_;
  mutable std::mutex socket_mutex_;
  static inline std::thread             io_thread;
  tcp::socket                           socket_;
  std::string                           host_;
  uint16_t                              port_;
  std::deque<std::vector<uint8_t>>      tx_queue_;
  bool                                  writing_    = false;
  size_t write_offset_ = 0;
  // The I/O thread owns the queue. Registry snapshots retain clients across disconnect.
  static inline std::vector<std::shared_ptr<TcpClient>> connections;
  void startWrite() {
    std::lock_guard lock(socket_mutex_);
    if (tx_queue_.empty() || !socket_.is_open()) return;
    writing_ = true;
    socket_.async_write_some(asio::buffer(tx_queue_.front()) + write_offset_,
                             [this, self = shared_from_this()](const asio::error_code& ec, std::size_t written) {
      if (written) CountTx(written);
      writing_ = false;
      if (ec) {
        // Handle disconnection / transmission error
        tx_queue_.clear();
        Disconnect(self);
        return;
      }
      write_offset_ += written;
      if (write_offset_ == tx_queue_.front().size()) {
        tx_queue_.pop_front();
        write_offset_ = 0;
      }
      startWrite();
    });
  }
  TcpClient() : socket_(io_context_) {}
public:
  static bool Init() {
    if (io_thread.joinable()) return true;
    io_context_.restart();
    work_guard_.emplace(io_context_.get_executor());
    io_thread = std::thread([]() { io_context_.run(); });
    return true;
  }
  static bool DeInit() {
    for (auto& client : GetConnections()) Disconnect(client);
    work_guard_.reset();
    if (io_thread.joinable()) io_thread.join();
    return true;
  }
  static std::shared_ptr<TcpClient> Connect(const std::string& host, uint16_t port, std::string& error, size_t rx_buf_kb = 1024, size_t tx_buf_kb = 1024) {
    if (auto existing = FindConnection(host, port)) return existing;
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
    std::lock_guard lock(registry_mutex_);
    if (auto existing = Lookup(host, port)) return existing;
    connections.push_back(client);
    return client;
  }
  void getAddress(std::string& host, uint16_t& port) {
    host = host_;
    port = port_;
  }
  static std::shared_ptr<TcpClient> FindConnection(const std::string& host, uint16_t port) {
    std::lock_guard lock(registry_mutex_);
    return Lookup(host, port);
  }
private:
  static std::shared_ptr<TcpClient> Lookup(const std::string& host, uint16_t port) {
    auto it = std::find_if(connections.begin(), connections.end(), [&](const auto& client) { return client->host_ == host && client->port_ == port; });
    return it != connections.end() ? *it : nullptr;
  }
public:
  static void Disconnect(std::shared_ptr<TcpClient> client) {
    {
      std::lock_guard lock(registry_mutex_);
      if (!std::erase(connections, client)) return;
      asio::post(io_context_, [client] {
        asio::error_code ec;
        std::lock_guard lock(client->socket_mutex_);
        client->socket_.close(ec);
      });
    }
    client->NotifyDisconnect();
  }
  bool Write(std::span<const uint8_t> data) override {
    if (DisconnectFlag()->load()) return false;
    if (data.empty()) return true;
    std::vector<uint8_t> buffer(data.begin(), data.end());
    std::lock_guard lock(registry_mutex_);
    if (std::ranges::find(connections, this, &std::shared_ptr<TcpClient>::get) == connections.end()) return false;
    asio::post(io_context_, [this, self = shared_from_this(), buffer = std::move(buffer)]() mutable {
      if (DisconnectFlag()->load()) return;
      tx_queue_.push_back(std::move(buffer));
      if (!writing_) startWrite();
    });
    return true;
  }
  size_t Read(std::span<uint8_t> data) override {
    if (data.empty() || DisconnectFlag()->load()) return 0;
    asio::error_code ec;
    std::unique_lock lock(socket_mutex_);
    auto n = socket_.read_some(asio::buffer(data.data(), data.size()), ec);
    lock.unlock();
    if (ec && ec != asio::error::would_block && ec != asio::error::try_again) {
      Disconnect(shared_from_this());
      return 0;
    }
    if (n) CountRx(n);
    return n;
  }
  size_t Available() const override {
    if (DisconnectFlag()->load()) return 0;
    asio::error_code ec;
    std::lock_guard lock(socket_mutex_);
    return socket_.available(ec);
  }
  static std::vector<std::shared_ptr<TcpClient>> GetConnections() {
    std::lock_guard lock(registry_mutex_);
    return connections;
  }
};
