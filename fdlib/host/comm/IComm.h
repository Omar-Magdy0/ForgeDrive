#pragma once
#include <atomic>
#include <chrono>
#include <memory>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
class IComm {
public:
  using Clock = std::chrono::steady_clock;
  struct Bandwidth {
    uint64_t rx = 0, tx = 0;
    double rxRate = 0, txRate = 0;
  };
private:
  std::atomic<uint64_t> rxBytes{0}, txBytes{0};
  Clock::time_point sampledAt = Clock::now();
  Bandwidth sample;

  // All windows observing this connection share the same disconnect state.
  std::shared_ptr<std::atomic_bool> disconnected_ = std::make_shared<std::atomic_bool>(false);
protected:
  void CountRx(size_t bytes) { rxBytes.fetch_add(bytes, std::memory_order_relaxed); }
  void CountTx(size_t bytes) { txBytes.fetch_add(bytes, std::memory_order_relaxed); }
  void NotifyDisconnect() {
    if (!disconnected_->exchange(true) && OnDisconnect) OnDisconnect();
  }
public:
  std::shared_ptr<const std::atomic_bool> DisconnectFlag() const { return disconnected_; }
  virtual ~IComm() = default;
  // One polling owner samples independently of concurrent transport callbacks.
  Bandwidth SampleBandwidth(Clock::time_point now) {
    const auto elapsed = now - sampledAt;
    if (elapsed < std::chrono::milliseconds(200)) return sample;
    const double seconds = std::chrono::duration<double>(elapsed).count();
    const auto rx = rxBytes.load(std::memory_order_relaxed);
    const auto tx = txBytes.load(std::memory_order_relaxed);
    sample = {rx, tx, (rx - sample.rx) / seconds, (tx - sample.tx) / seconds};
    sampledAt = now;
    return sample;
  }
  // Data transfer
  virtual bool   Write(std::span<const uint8_t> data) = 0;
  virtual size_t Read(std::span<uint8_t> data)        = 0;
  virtual size_t Available() const                    = 0;
  // Events
  std::function<void()>    OnConnect;
  std::function<void()>    OnDisconnect;
  std::function<void(int)> OnError;
};