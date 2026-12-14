#include "components/ft0203/ft0203.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace esphome;
using namespace esphome::ft0203;

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

class TestHub : public FT0203Hub {
 public:
  TestHub() : FT0203Hub(0x1130, 0x0829) {
    set_connected_binary_sensor(&connected);
    set_sensor(Field::INDOOR_TEMPERATURE, &temperature);
    on_connected();
  }
  using FT0203Hub::on_disconnected;
  using FT0203Hub::resynchronise_;
  using FT0203Hub::start_exchange_;
  bool draining() const { return draining_; }
  bool busy() const { return busy_.load(); }
  bool identified() const { return info_done_; }
  uint8_t failures() const { return failures_; }
  uint32_t session() const { return session_.load(); }
  bool result_pending() const { return result_.load() != Result::NONE; }
  binary_sensor::BinarySensor connected;
  sensor::Sensor temperature;

  void finish_out(bool success = true) {
    auto callback = outgoing.back().callback;
    callback({success, nullptr, success ? REPORT_SIZE : 0});
  }
  void feed(const std::vector<uint8_t> &report, bool success = true) {
    auto callback = incoming.back();
    callback({success, report.data(), report.size()});
  }
  void initialise() {
    loop();  // Submit the initial drain read.
    test_now += 200;
    loop();  // Cancel the idle drain read.
    CHECK(!draining());
    loop();  // Request device info.
    CHECK(outgoing.back().data[1] == COMMAND_INFO);
    finish_out();
    feed({0x0b, 0x01, 0x0a, 0x40, 0x00, 0xfb, 0x73, 0x8c, 0x40, 0x00, 0x90});
    loop();
    CHECK(identified());
  }
  void echo() {
    CHECK(start_exchange_(COMMAND_CURRENT));
    finish_out();
    std::vector<uint8_t> report(REPORT_SIZE, 0);
    report[0] = 3;
    report[1] = 4;
    report[2] = 7;
    feed(report);
    loop();
  }
};

static std::vector<uint8_t> fixture(const char *path) {
  std::ifstream stream(path);
  std::string line;
  while (std::getline(stream, line)) {
    line = line.substr(0, line.find('#'));
    line.erase(std::remove_if(line.begin(), line.end(), [](unsigned char c) { return std::isspace(c); }), line.end());
    if (line.empty())
      continue;
    std::vector<uint8_t> packet;
    for (size_t i = 0; i < line.size(); i += 2)
      packet.push_back(static_cast<uint8_t>(std::stoul(line.substr(i, 2), nullptr, 16)));
    CHECK(packet.size() == CURRENT_PACKET_LENGTH);
    return packet;
  }
  throw std::runtime_error("No fixture packet");
}

static void good_reading(TestHub &hub, const std::vector<uint8_t> &packet, bool already_started = false) {
  if (!already_started)
    CHECK(hub.start_exchange_(COMMAND_CURRENT));
  CHECK(hub.busy());
  CHECK(hub.outgoing.back().data[1] == COMMAND_CURRENT);
  hub.finish_out();
  hub.feed({packet.begin(), packet.begin() + REPORT_SIZE});
  CHECK(hub.busy());
  CHECK(!hub.result_pending());
  CHECK(hub.temperature.states.empty() || std::isnan(hub.temperature.states.back()));
  std::vector<uint8_t> tail(REPORT_SIZE, 0);
  std::copy(packet.begin() + REPORT_SIZE, packet.end(), tail.begin());
  hub.feed(tail);
  hub.loop();
  CHECK(!hub.warning);
  CHECK(hub.failures() == 0);
  CHECK(hub.connected.states.back());
  CHECK(std::isfinite(hub.temperature.states.back()));
}

static bool logged(const std::string &text) {
  return std::any_of(test_logs.begin(), test_logs.end(), [&](const auto &line) { return line.find(text) != std::string::npos; });
}

int main(int argc, char **argv) {
  try {
    CHECK(argc == 3);
    const std::string name = argv[1];
    TestHub hub;
    hub.initialise();
    if (name == "echo_recovery") {
      const auto session = hub.session();
      hub.echo();
      hub.echo();
      CHECK(!hub.draining());
      CHECK(hub.temperature.states.empty());
      hub.echo();
      CHECK(hub.draining());
      CHECK(!hub.identified());
      CHECK(hub.session() != session);
      CHECK(hub.warning);
      CHECK(!hub.connected.states.back());
      CHECK(std::isnan(hub.temperature.states.back()));
      CHECK(logged("03.04.07"));
      CHECK(logged("repeating device info"));
    } else if (name == "cooldown_and_reidentify") {
      for (int i = 0; i < 3; i++) hub.echo();
      const auto reads = hub.incoming.size();
      const auto writes = hub.outgoing.size();
      hub.loop();
      test_now += 1999;
      hub.loop();
      CHECK(hub.incoming.size() == reads);
      CHECK(hub.outgoing.size() == writes);
      test_now++;
      hub.loop();
      CHECK(hub.incoming.size() == reads + 1);
      test_now += 200;
      hub.loop();
      hub.loop();
      CHECK(hub.outgoing.size() == writes + 1);
      CHECK(hub.outgoing.back().data[1] == COMMAND_INFO);
      hub.finish_out();
      hub.feed({0x0b, 0x01, 0x0a, 0x40, 0x00, 0xfb, 0x73, 0x8c, 0x40, 0x00, 0x90});
      hub.loop();
      CHECK(hub.identified());
      CHECK(hub.warning);
      CHECK(!hub.connected.states.back());
      hub.loop();
      CHECK(hub.outgoing.back().data[1] == COMMAND_CURRENT);
      good_reading(hub, fixture(argv[2]), true);
    } else if (name == "bounded_drain") {
      hub.resynchronise_();
      test_now += 2000;
      hub.loop();
      for (int i = 0; i < 8; i++) {
        hub.feed(std::vector<uint8_t>(REPORT_SIZE, 0));
        hub.loop();
      }
      CHECK(!hub.draining());
      CHECK(!hub.busy());
      hub.loop();
      CHECK(hub.outgoing.back().data[1] == COMMAND_INFO);
    } else if (name == "stale_exchange_callback") {
      CHECK(hub.start_exchange_(COMMAND_CURRENT));
      hub.finish_out();
      const auto old_in = hub.incoming.back();
      const auto old_out = hub.outgoing.back().callback;
      hub.resynchronise_();
      test_now += 2000;
      hub.loop();
      const auto reads = hub.incoming.size();
      const uint8_t echo[] = {3, 4, 7};
      old_in({true, echo, sizeof(echo)});
      old_out({true, nullptr, REPORT_SIZE});
      CHECK(hub.incoming.size() == reads);
      CHECK(!hub.result_pending());
      CHECK(hub.draining());
      CHECK(hub.busy());
    } else if (name == "disconnect_during_recovery") {
      hub.resynchronise_();
      test_now += 2000;
      hub.loop();
      const auto callback = hub.incoming.back();
      hub.on_disconnected();
      callback({false, nullptr, 0});
      CHECK(!hub.result_pending());
      CHECK(!hub.draining());
      CHECK(!hub.busy());
      CHECK(!hub.connected.states.back());
      const auto writes = hub.outgoing.size();
      hub.loop();
      CHECK(hub.outgoing.size() == writes);
    } else if (name == "normal_two_report_reading") {
      good_reading(hub, fixture(argv[2]));
    } else if (name == "transfer_diagnostics") {
      hub.accept_out = false;
      CHECK(!hub.start_exchange_(COMMAND_CURRENT));
      CHECK(logged("Could not submit USB OUT"));
      hub.accept_out = true;
      CHECK(hub.start_exchange_(COMMAND_CURRENT));
      hub.accept_in = false;
      hub.finish_out();
      hub.loop();
      CHECK(logged("Could not submit USB IN"));
      hub.accept_in = true;
      CHECK(hub.start_exchange_(COMMAND_CURRENT));
      hub.finish_out();
      hub.feed({}, false);
      hub.loop();
      CHECK(logged("USB IN failed"));
      CHECK(hub.draining());
    } else if (name == "framing_diagnostics") {
      CHECK(hub.start_exchange_(COMMAND_CURRENT));
      hub.finish_out();
      hub.feed({3, 4, 8});
      hub.loop();
      CHECK(logged("Invalid packet length or checksum"));
      CHECK(hub.start_exchange_(COMMAND_CURRENT));
      hub.finish_out();
      hub.feed({3, 1, 4});
      hub.loop();
      CHECK(logged("Unexpected response command 01 (expected 04)"));
    } else if (name == "late_drain_callback") {
      hub.resynchronise_();
      test_now += 2000;
      hub.loop();
      const auto callback = hub.incoming.back();
      test_now += 200;
      hub.loop();
      hub.loop();
      CHECK(hub.busy());
      callback({false, nullptr, 0});
      CHECK(!hub.result_pending());
      CHECK(hub.busy());
    } else {
      throw std::runtime_error("Unknown test case");
    }
    std::cout << "PASS " << name << '\n';
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
  }
}
