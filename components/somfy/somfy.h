#pragma once

#include "esphome/core/automation.h"
#include "esphome/core/preferences.h"
#include "esphome/components/remote_transmitter/remote_transmitter.h"

namespace esphome {
namespace somfy {

enum SomfyCommand : uint8_t {
    SOMFY_MY = 0x1,
    SOMFY_UP = 0x2,
    SOMFY_MYUP = 0x3,
    SOMFY_DOWN = 0x4,
    SOMFY_MYDOWN = 0x5,
    SOMFY_UPDOWN = 0x6,
    SOMFY_MYUPDOWN = 0x7,
    SOMFY_PROG = 0x8,
    SOMFY_SUNFLAG = 0x9,
    SOMFY_FLAG = 0xA,
    SOMFY_STEPDOWN = 0xB,
    SOMFY_TOGGLE = 0xC,
    SOMFY_SENSOR = 0xE,
};

class SomfySensor {
 public:
  virtual void update_sunny(uint32_t address, bool value) {}
  virtual void update_windy(uint32_t address, bool value) {}
};

class SomfyComponent : public Component, public remote_base::RemoteReceiverListener {
 public:
  float get_setup_priority() const override { return setup_priority::LATE; }
  void setup() override;
  void dump_config() override;
  bool on_receive(remote_base::RemoteReceiveData data) override;
  void send_command(SomfyCommand command, uint32_t repeat = 4);
  void set_code(uint16_t code);
  uint16_t get_code() const { return this->code_; }
  void set_initial_code(uint16_t code) {
    this->initial_code_ = code;
    this->has_initial_code_ = true;
  }
  void set_save_immediately(bool save_immediately) { this->save_immediately_ = save_immediately; }
  void set_tx(remote_transmitter::RemoteTransmitterComponent *tx) { this->tx_ = tx; }
  void set_address(uint32_t address) { this->address_ = address; }
  void add_sensor(SomfySensor *sensor) { this->sensors_.push_back(sensor); }
  void add_on_command_callback(std::function<void(uint32_t, uint8_t, uint16_t)> &&callback) {
    this->command_callback_.add(std::move(callback));
  }
 protected:
  remote_transmitter::RemoteTransmitterComponent *tx_{nullptr};
  ESPPreferenceObject preferences_;
  uint32_t address_;
  void save_code_(bool sync);
  uint16_t code_{0};
  uint16_t initial_code_{0};
  bool has_initial_code_{false};
  bool save_immediately_{false};
  std::vector<SomfySensor *> sensors_;
  CallbackManager<void(uint32_t, uint8_t, uint16_t)> command_callback_;
};

class SomfyCommandTrigger : public Trigger<uint32_t, uint8_t, uint16_t> {
 public:
  explicit SomfyCommandTrigger(SomfyComponent *parent) {
    parent->add_on_command_callback(
        [this](uint32_t address, uint8_t command, uint16_t code) { this->trigger(address, command, code); });
  }
};

}  // namespace somfy
}  // namespace esphome
