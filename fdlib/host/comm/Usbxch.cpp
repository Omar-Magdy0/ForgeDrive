#include "Usbxch.h"
#include <algorithm>
namespace {
std::string read_string_descriptor(libusb_device_handle* handle, uint8_t index) {
  if (index == 0) return {};
  unsigned char buffer[256];
  const int     length = libusb_get_string_descriptor_ascii(handle, index, buffer, sizeof(buffer));
  if (length <= 0) return {};
  return {reinterpret_cast<const char*>(buffer), static_cast<std::size_t>(length)};
}
} // namespace
Usbxch::~Usbxch() = default;
int Usbxch::arm_rx() {
  const size_t available = rx_stream.Capacity() - rx_stream.Size();
  if (available == 0) return false;
  if (disconnect_req || rx_active_) return false;
  rx_active_ = true;
  size_t   c1, c2;
  uint8_t *w1, *w2;
  rx_stream.WriteReserve(available, &w1, &c1, &w2, &c2);
  libusb_fill_bulk_transfer(rx_transfer, handle_, BulkInEp, w1, c1, rx_callback, this, 0);
  const int rc = libusb_submit_transfer(rx_transfer);
  if (rc != LIBUSB_SUCCESS) {
    disconnect_req.store(true);
    rx_active_ = false;
    error_ = rc;
    return false;
  }
  return true;
}
int Usbxch::arm_tx() {
  if (disconnect_req || tx_active_) return false;
  tx_active_ = true;
  const size_t to_send = tx_stream.Size();
  if (to_send == 0) {
    tx_active_ = false;
    return false;
  }
  size_t   c1, c2;
  uint8_t *r1, *r2;
  tx_stream.ReadReserve(&r1, &c1, &r2, &c2);
  libusb_fill_bulk_transfer(tx_transfer, handle_, BulkOutEp, r1, c1, tx_callback, this, 0);
  const int rc = libusb_submit_transfer(tx_transfer);
  if (rc != LIBUSB_SUCCESS) {
    disconnect_req.store(true);
    tx_active_ = false;
    error_ = rc;
    return false;
  }
  return true;
}
std::vector<UsbDeviceInfo>& Usbxch::Scan() {
  libusb_device** libusb_devices = nullptr;
  for (auto& device : devices) {
    if (device._libusb_device) libusb_unref_device(device._libusb_device);
  }
  devices.clear();
  const ssize_t count = libusb_get_device_list(context_, &libusb_devices);
  if (count < 0) return devices;
  for (ssize_t i = 0; i < count; ++i) {
    libusb_device*           device = libusb_devices[i];
    libusb_device_descriptor descriptor{};
    if (libusb_get_device_descriptor(device, &descriptor) != LIBUSB_SUCCESS) continue;
    UsbDeviceInfo info{};
    info.vid                     = descriptor.idVendor;
    info.pid                     = descriptor.idProduct;
    info.bus                     = libusb_get_bus_number(device);
    info.address                 = libusb_get_device_address(device);
    libusb_device_handle* handle = nullptr;
    bool                  opened = (libusb_open(device, &handle) == LIBUSB_SUCCESS);
    if (opened) {
      info.manufacturer                       = read_string_descriptor(handle, descriptor.iManufacturer);
      info.product                            = read_string_descriptor(handle, descriptor.iProduct);
      info.serialNumber                       = read_string_descriptor(handle, descriptor.iSerialNumber);
      libusb_config_descriptor* configuration = nullptr;
      if (libusb_get_active_config_descriptor(device, &configuration) == LIBUSB_SUCCESS) {
        for (uint8_t interface_index = 0; interface_index < configuration->bNumInterfaces; ++interface_index) {
          const libusb_interface& interface = configuration->interface[interface_index];
          if (interface.num_altsetting == 0) continue;
          const auto&      alt_setting = interface.altsetting[0];
          UsbInterfaceInfo intf_info{};
          intf_info.number             = alt_setting.bInterfaceNumber;
          intf_info.bInterfaceClass    = alt_setting.bInterfaceClass;
          intf_info.bInterfaceSubClass = alt_setting.bInterfaceSubClass;
          intf_info.bInterfaceProtocol = alt_setting.bInterfaceProtocol;
          if (opened && alt_setting.iInterface != 0) // Read optional human-readable interface name if handle is valid
          {
            intf_info.name = read_string_descriptor(handle, alt_setting.iInterface);
          }
          // Avoid duplicate alternate settings for the same interface number
          auto it = std::find_if(info.interfaces.begin(), info.interfaces.end(),
                                 [&intf_info](const UsbInterfaceInfo& existing) { return existing.number == intf_info.number; });
          if (it == info.interfaces.end()) { info.interfaces.push_back(std::move(intf_info)); }
        }
        libusb_free_config_descriptor(configuration);
      }
      libusb_close(handle);
      info._libusb_device = libusb_ref_device(device);
      devices.push_back(std::move(info));
    }
  }
  libusb_free_device_list(libusb_devices, 1);
  return devices;
}
bool Usbxch::Init(unsigned int timeout_ms) {
  if (context_ != nullptr) return true;
  timeout = timeout_ms;
  running = true;
  int status = libusb_init(&context_);
  if (status != LIBUSB_SUCCESS) {
    context_ = nullptr;
    return false;
  }
  libusb_hotplug_register_callback(context_, LIBUSB_HOTPLUG_EVENT_DEVICE_ARRIVED | LIBUSB_HOTPLUG_EVENT_DEVICE_LEFT, LIBUSB_HOTPLUG_ENUMERATE,
                                   LIBUSB_HOTPLUG_MATCH_ANY, LIBUSB_HOTPLUG_MATCH_ANY, LIBUSB_HOTPLUG_MATCH_ANY, hotplugCallback, nullptr, &hotplug_handle);
  event_thread_ = std::thread(event_loop);
  libusb_set_option(context_, LIBUSB_OPTION_LOG_LEVEL, LIBUSB_LOG_LEVEL_WARNING); // Configure libusb logging.
  Scan();
  return true;
}
bool Usbxch::DeInit() {
  {
    std::unique_lock lock(connected_devices_mutex_);
    for (auto* device : connected_devices_) device->Disconnect();
    drained_.wait(lock, [] { return connected_devices_.empty(); });
  }
  running = false;
  if (context_ == nullptr) return true;
  if (event_thread_.joinable()) event_thread_.join();
  for (auto& device : devices) libusb_unref_device(device._libusb_device);
  devices.clear();
  libusb_exit(context_);
  context_ = nullptr;
  return true;
}
Usbxch* Usbxch::Connect(const UsbDeviceInfo& device, std::string& error, std::shared_ptr<const std::atomic_bool>* flag) {
  if (device.interfaces.empty()) {
    error = "NO_INTERFACES";
    return nullptr;
  }
  Usbxch* ret      = new Usbxch;
  ret->device_info = device;
  int ec           = LIBUSB_SUCCESS;
  do {
    // 1. Open device
    ec = libusb_open(device._libusb_device, &ret->handle_);
    if (ec != LIBUSB_SUCCESS) break;
    // 2. Enable automatic kernel driver detachment (where supported)
    ec = libusb_set_auto_detach_kernel_driver(ret->handle_, 1);
    if (ec != LIBUSB_SUCCESS && ec != LIBUSB_ERROR_NOT_SUPPORTED) {
      libusb_close(ret->handle_);
      break;
    }
    // 3. Claim interface
    ret->interface_number_ = device.interfaces.at(0).number;
    ec                     = libusb_claim_interface(ret->handle_, ret->interface_number_);
    if (ec != LIBUSB_SUCCESS) {
      libusb_close(ret->handle_);
      break;
    }
    ret->rx_transfer = libusb_alloc_transfer(0);
    ret->tx_transfer = libusb_alloc_transfer(0);
    if (!ret->rx_transfer || !ret->tx_transfer) {
      ec = LIBUSB_ERROR_NO_MEM;
      if (ret->rx_transfer) libusb_free_transfer(ret->rx_transfer);
      if (ret->tx_transfer) libusb_free_transfer(ret->tx_transfer);
      ret->rx_transfer = nullptr;
      ret->tx_transfer = nullptr;
      libusb_release_interface(ret->handle_, ret->interface_number_);
      libusb_close(ret->handle_);
      break;
    }
  } while (0);
  if (ec != LIBUSB_SUCCESS) {
    error = libusb_error_name(ec);
    delete ret;
    return nullptr;
  }
  // If we reached here , creation was a success
  ret->rx_stream.Clear();
  ret->tx_stream.Clear();
  ret->disconnect_req.store(false);
  if (ret->OnConnect) ret->OnConnect();
  {
    std::lock_guard<std::mutex> lock(connected_devices_mutex_);
    connected_devices_.push_back(ret);
    if (flag) *flag = ret->DisconnectFlag();
    std::lock_guard transferLock(ret->transfer_mutex_);
    ret->arm_rx();
  }
  return ret;
}
bool Usbxch::WithConnection(Usbxch* device, const std::function<bool(IComm&)>& operation) {
  std::lock_guard lock(connected_devices_mutex_);
  auto it = std::ranges::find(connected_devices_, device);
  return it != connected_devices_.end() && !(*it)->disconnect_req.load() && operation(**it);
}
void Usbxch::Disconnect(Usbxch* device) {
  WithConnection(device, [](IComm& comm) {
    static_cast<Usbxch&>(comm).Disconnect();
    return true;
  });
}
const UsbDeviceInfo&              Usbxch::GetDeviceInfo() const { return device_info; }
const std::vector<UsbDeviceInfo>& Usbxch::GetDiscoveredDevices() { return devices; }
std::vector<std::pair<Usbxch*, UsbDeviceInfo>> Usbxch::Snapshot() {
  std::lock_guard                                lock(connected_devices_mutex_);
  std::vector<std::pair<Usbxch*, UsbDeviceInfo>> result;
  for (auto* device : connected_devices_)
    if (!device->disconnect_req.load()) result.emplace_back(device, device->GetDeviceInfo());
  return result;
}
Usbxch*                           Usbxch::FindConnection(const UsbDeviceInfo& device) {
  std::lock_guard lock(connected_devices_mutex_);
  const auto& connections = connected_devices_;
  auto        it          = std::find_if(connections.begin(), connections.end(), [&](const Usbxch* conn) { return !conn->disconnect_req && conn->GetDeviceInfo() == device; });
  return it != connections.end() ? *it : nullptr;
}
void Usbxch::Disconnect() {
  std::lock_guard lock(transfer_mutex_);
  disconnect_req.store(true);
  if (rx_active_) libusb_cancel_transfer(rx_transfer);
  if (tx_active_) libusb_cancel_transfer(tx_transfer);
}
void Usbxch::FinishDisconnect() {
  if (rx_transfer) libusb_free_transfer(rx_transfer);
  rx_transfer = nullptr;
  if (tx_transfer) libusb_free_transfer(tx_transfer);
  tx_transfer = nullptr;
  libusb_release_interface(handle_, interface_number_);
  libusb_close(handle_);
  handle_ = nullptr;
  if (error_ && OnError) OnError(error_);
  NotifyDisconnect();
}
bool Usbxch::Write(std::span<const uint8_t> data) {
  std::lock_guard lock(transfer_mutex_);
  if (disconnect_req) return false;
  if (data.empty()) return true;
  size_t   c1, c2;
  uint8_t *w1, *w2;
  bool     suc = tx_stream.WriteReserve(data.size(), &w1, &c1, &w2, &c2);
  if (!suc) return false;
  memcpy(w1, data.data(), c1);
  if (c2) memcpy(w2, data.data() + c1, c2);
  tx_stream.WriteCommit(data.size());
  arm_tx();
  return suc;
}
size_t Usbxch::Read(std::span<uint8_t> data) {
  std::lock_guard lock(transfer_mutex_);
  auto c = rx_stream.Size();
  if (!c || data.size() == 0) return 0;
  auto     rd = std::min(c, data.size());
  size_t   c1, c2;
  uint8_t* r1;
  uint8_t* r2;
  rx_stream.ReadReserve(&r1, &c1, &r2, &c2);
  size_t remaining = rd;
  size_t n1        = std::min<size_t>(c1, remaining);
  memcpy(data.data(), r1, n1);
  remaining -= n1;
  if (remaining) {
    size_t n2 = std::min<size_t>(c2, remaining);
    memcpy(data.data() + n1, r2, n2);
  }
  rx_stream.ReadCommit(rd);
  CountRx(rd);
  arm_rx();
  return static_cast<int>(rd);
}
size_t Usbxch::Available() const { return rx_stream.Size(); }
void   Usbxch::event_loop() {
  while (running) {
    timeval tv{};
    tv.tv_sec  = 0;
    tv.tv_usec = timeout;
    libusb_handle_events_timeout(context_, &tv);
    std::vector<Usbxch*> Disconnected;
    {
      std::lock_guard<std::mutex> lock(connected_devices_mutex_);
      for (auto it = connected_devices_.begin(); it != connected_devices_.end();) {
        Usbxch* dev = *it;
        if (dev->disconnect_req.load()) dev->Disconnect();
        std::lock_guard transferLock(dev->transfer_mutex_);
        if (dev->disconnect_req.load(std::memory_order_acquire) && !dev->rx_active_ &&
            !dev->tx_active_) {
          Disconnected.push_back(dev);
          it = connected_devices_.erase(it);
        } else {
          ++it;
        }
      }
    }
    if (!Disconnected.empty()) drained_.notify_all();
    for (Usbxch* dev : Disconnected) {
      dev->FinishDisconnect();
      delete dev;
    }
  }
}
void LIBUSB_CALL Usbxch::rx_callback(libusb_transfer* transfer) {
  auto* ctx = static_cast<Usbxch*>(transfer->user_data);
  std::lock_guard lock(ctx->transfer_mutex_);
  ctx->rx_active_ = false;
  if (transfer->status == LIBUSB_TRANSFER_COMPLETED) {
    ctx->rx_stream.WriteCommit(transfer->actual_length);
    ctx->arm_rx();
  } else {
    ctx->disconnect_req.store(true);
    if (transfer->status == LIBUSB_TRANSFER_ERROR) ctx->error_ = transfer->status;
  }
}
void LIBUSB_CALL Usbxch::tx_callback(libusb_transfer* transfer) {
  auto* ctx = static_cast<Usbxch*>(transfer->user_data);
  std::lock_guard lock(ctx->transfer_mutex_);
  ctx->tx_active_ = false;
  if (transfer->status == LIBUSB_TRANSFER_COMPLETED) {
    ctx->CountTx(transfer->actual_length);
    ctx->tx_stream.ReadCommit(transfer->actual_length);
    ctx->arm_tx();
  } else {
    ctx->disconnect_req.store(true);
    if (transfer->status == LIBUSB_TRANSFER_ERROR) ctx->error_ = transfer->status;
  }
}
// TODO: Finalize Hotplug feature and fully implement it
int LIBUSB_CALL Usbxch::hotplugCallback(libusb_context* ctx, libusb_device* dev, libusb_hotplug_event event, void* user_data) {
  if (event == LIBUSB_HOTPLUG_EVENT_DEVICE_ARRIVED) {
  } else if (event == LIBUSB_HOTPLUG_EVENT_DEVICE_LEFT) {
  }
  return 0;
}