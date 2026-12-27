#include "Usbxch.h"
#include <condition_variable>
#include <queue>
// Simulate libusb callbacks without opening a physical device.
namespace {
std::mutex mutex;
std::condition_variable cv;
std::queue<libusb_transfer*> pending;
}
extern "C" {
int libusb_init(libusb_context** context) { *context = reinterpret_cast<libusb_context*>(&mutex); return 0; }
void libusb_exit(libusb_context*) {}
int libusb_set_option(libusb_context*, libusb_option, ...) { return 0; }
int libusb_hotplug_register_callback(libusb_context*, int, int, int, int, int, libusb_hotplug_callback_fn, void*, libusb_hotplug_callback_handle*) { return 0; }
ssize_t libusb_get_device_list(libusb_context*, libusb_device***) { return -1; }
int libusb_open(libusb_device*, libusb_device_handle** handle) { *handle = reinterpret_cast<libusb_device_handle*>(&mutex); return 0; }
int libusb_set_auto_detach_kernel_driver(libusb_device_handle*, int) { return 0; }
int libusb_claim_interface(libusb_device_handle*, int) { return 0; }
int libusb_release_interface(libusb_device_handle*, int) { return 0; }
void libusb_close(libusb_device_handle*) {}
int libusb_submit_transfer(libusb_transfer* transfer) {
  transfer->status = LIBUSB_TRANSFER_COMPLETED;
  return 0;
}
int libusb_cancel_transfer(libusb_transfer* transfer) {
  std::lock_guard lock(mutex);
  if (transfer->status == LIBUSB_TRANSFER_CANCELLED) return LIBUSB_ERROR_NOT_FOUND;
  transfer->status = LIBUSB_TRANSFER_CANCELLED;
  pending.push(transfer);
  cv.notify_one();
  return 0;
}
int libusb_handle_events_timeout(libusb_context*, timeval* timeout) {
  std::unique_lock lock(mutex);
  if (!cv.wait_for(lock, std::chrono::microseconds(timeout->tv_usec), [] { return !pending.empty(); })) return 0;
  auto* transfer = pending.front();
  pending.pop();
  lock.unlock();
  transfer->callback(transfer);
  return 0;
}
}
int main() {
  for (int cycle = 0; cycle < 4; ++cycle) {
    if (!Usbxch::Init(1000)) return 1;
    UsbDeviceInfo info{};
    info.interfaces.emplace_back();
    std::string error;
    std::shared_ptr<const std::atomic_bool> flag;
    auto* dev = Usbxch::Connect(info, error, &flag);
    if (!dev) return 1;
    uint8_t byte = 42;
    if (!Usbxch::WithConnection(dev, [&](IComm& comm) { return comm.Write({&byte, 1}); })) return 1;
    Usbxch::DeInit();
    if (!flag->load() || !pending.empty()) return 1;
  }
}
