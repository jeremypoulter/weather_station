#pragma once

// Minimal host-side substitutes. These exercise the real FT0203Hub implementation,
// not ESP-IDF's USB stack, scheduler or concurrent callback execution.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

inline uint32_t test_now = 100;
inline std::vector<std::string> test_logs;
inline std::vector<std::pair<std::string, uint8_t>> endpoint_operations;
inline void test_log(const char *, const char *format, ...) {
  char buffer[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  test_logs.emplace_back(buffer);
}

#define ESP_LOGD(...) test_log(__VA_ARGS__)
#define ESP_LOGV(...) test_log(__VA_ARGS__)
#define ESP_LOGW(...) test_log(__VA_ARGS__)
#define ESP_LOGE(...) test_log(__VA_ARGS__)
#define ESP_LOGI(...) test_log(__VA_ARGS__)
#define ESP_LOGCONFIG(...) test_log(__VA_ARGS__)
#define LOG_BINARY_SENSOR(prefix, name, sensor) ((void) (sensor))
#define LOG_SENSOR(prefix, name, sensor) ((void) (sensor))
#define LOG_STR(value) value

constexpr int ESP_OK = 0;
inline const char *esp_err_to_name(int) { return "mock error"; }
inline int usb_host_interface_claim(int, int, uint8_t, uint8_t) { return ESP_OK; }
inline int usb_host_interface_release(int, int, uint8_t) { return ESP_OK; }
inline int usb_host_endpoint_halt(int, uint8_t endpoint) {
  endpoint_operations.emplace_back("halt", endpoint);
  return ESP_OK;
}
inline int usb_host_endpoint_flush(int, uint8_t endpoint) {
  endpoint_operations.emplace_back("flush", endpoint);
  return ESP_OK;
}
inline int usb_host_endpoint_clear(int, uint8_t endpoint) {
  endpoint_operations.emplace_back("clear", endpoint);
  return ESP_OK;
}

namespace esphome {
inline uint32_t millis() { return test_now; }
inline std::string format_hex_pretty(const uint8_t *data, size_t count) {
  std::string result;
  for (size_t i = 0; i < count; i++) {
    char byte[4];
    snprintf(byte, sizeof(byte), "%02X", data[i]);
    if (i != 0)
      result += '.';
    result += byte;
  }
  return result;
}
struct Application {
  void wake_loop_threadsafe() {}
};
inline Application App;
class Component {
 public:
  virtual ~Component() = default;
  virtual void loop() {}
  virtual void dump_config() {}
  void enable_loop() {}
  void disable_loop() {}
  void enable_loop_soon_any_context() {}
  void status_set_error(const char *) { error = true; }
  void status_clear_error() { error = false; }
  void status_set_warning(const char *) { warning = true; }
  void status_clear_warning() { warning = false; }
  bool warning = false;
  bool error = false;
};
namespace sensor {
class Sensor {
 public:
  void publish_state(float value) { states.push_back(value); }
  std::vector<float> states;
};
}  // namespace sensor
namespace binary_sensor {
class BinarySensor {
 public:
  void publish_state(bool value) { states.push_back(value); }
  std::vector<bool> states;
};
}  // namespace binary_sensor
namespace usb_host {
constexpr int USB_CLIENT_CONNECTED = 1;
struct TransferStatus {
  bool success;
  const uint8_t *data;
  size_t data_len;
};
using Callback = std::function<void(const TransferStatus &)>;
class USBClient : public Component {
 public:
  USBClient(uint16_t, uint16_t) {}
  struct Outgoing {
    uint8_t endpoint;
    std::vector<uint8_t> data;
    Callback callback;
  };
  bool transfer_out(uint8_t endpoint, Callback callback, const uint8_t *data, size_t count) {
    if (!accept_out)
      return false;
    outgoing.push_back({endpoint, {data, data + count}, std::move(callback)});
    return true;
  }
  bool transfer_in(uint8_t, Callback callback, size_t) {
    if (!accept_in)
      return false;
    incoming.push_back(std::move(callback));
    return true;
  }
  void disconnect() { on_disconnected(); }
  bool accept_out = true;
  bool accept_in = true;
  std::vector<Outgoing> outgoing;
  std::vector<Callback> incoming;

 protected:
  virtual void on_connected() {}
  virtual void on_disconnected() { state_ = 0; }
  bool process_usb_events_() { return false; }
  int state_ = USB_CLIENT_CONNECTED;
  int handle_ = 1;
  int device_handle_ = 1;
};
}  // namespace usb_host
}  // namespace esphome
