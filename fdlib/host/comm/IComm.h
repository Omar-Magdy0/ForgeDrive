#pragma once
#include <atomic>
#include <memory>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
class IComm {
  // All windows observing this connection share the same disconnect state.
  std::shared_ptr<std::atomic_bool> disconnected_ = std::make_shared<std::atomic_bool>(false);
protected:
  void NotifyDisconnect() {
    if (!disconnected_->exchange(true) && OnDisconnect) OnDisconnect();
  }
public:
  std::shared_ptr<const std::atomic_bool> DisconnectFlag() const { return disconnected_; }
  virtual ~IComm() = default;
  // Data transfer
  virtual bool   Write(std::span<const uint8_t> data) = 0;
  virtual size_t Read(std::span<uint8_t> data)        = 0;
  virtual size_t Available() const                    = 0;
  // Events
  std::function<void()>    OnConnect;
  std::function<void()>    OnDisconnect;
  std::function<void(int)> OnError;
};