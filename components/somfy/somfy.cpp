#include <cinttypes>
#include <cstdio>
#include "esphome/core/log.h"
#include "esphome/core/helpers.h"
#include "esphome/core/hal.h"
#include "somfy.h"

namespace esphome {
namespace somfy {

static const char *const TAG = "somfy";
static const int32_t SYMBOL = 640;

void SomfyComponent::dump_config() {
  ESP_LOGCONFIG(TAG, "Somfy:");
  ESP_LOGCONFIG(TAG, "  Name: %" PRIx32, this->address_);
  ESP_LOGCONFIG(TAG, "  Code: %" PRIu16, this->code_);
  ESP_LOGCONFIG(TAG, "  Save immediately: %s", YESNO(this->save_immediately_));
}

void SomfyComponent::setup() {
  // Same key as the old format_hex() string so stored rolling codes survive
  char key[16];
  snprintf(key, sizeof(key), "Somfy: %08" PRIx32, this->address_);
  uint32_t type = fnv1_hash(std::string(key));
  this->preferences_ = global_preferences->make_preference<uint16_t>(type);
  if (!this->preferences_.load(&this->code_) && this->has_initial_code_) {
    // Nothing stored yet (first boot): start at the configured code and write it to flash right away
    ESP_LOGW(TAG, "Somfy %06" PRIX32 ": no stored code, starting at %" PRIu16, this->address_, this->initial_code_);
    this->code_ = this->initial_code_;
    this->save_code_(true);
  }
}

void SomfyComponent::save_code_(bool sync) {
  this->preferences_.save(&this->code_);
  // Preferences are normally written to flash every flash_write_interval (default 1 min); a power cut
  // before that would make the next commands reuse codes the motor has already seen, which it ignores
  if (sync) {
    global_preferences->sync();
  }
}

void SomfyComponent::set_code(uint16_t code) {
  ESP_LOGD(TAG, "Somfy updating code to %" PRIu16 " from %" PRIu16, code, this->code_);
  this->code_ = code;
  this->save_code_(this->save_immediately_);
}

void SomfyComponent::send_command(SomfyCommand command, uint32_t repeat) {
  uint8_t frame[7];
  frame[0] = 0xA7;                   // encryption key. Doesn't matter much
  frame[1] = command << 4;           // which button did  you press? The 4 LSB will be the checksum
  frame[2] = this->code_ >> 8;       // rolling code (big endian)
  frame[3] = this->code_;            // rolling code
  frame[4] = this->address_ >> 16;   // remote address
  frame[5] = this->address_ >> 8;    // remote address
  frame[6] = this->address_;         // remote address

  ESP_LOGD(TAG, "Somfy sending 0x%" PRIX8 " repeated %" PRIu32 " times", command, repeat);

  // crc
  uint8_t crc = 0;
  for (uint8_t i = 0; i < 7; i++) {
    crc ^= frame[i];
    crc ^= frame[i] >> 4;
  }
  frame[1] |= crc & 0xF;

  // obfuscation
  for (uint8_t i = 1; i < 7; i++) {
    frame[i] ^= frame[i - 1];
  }

  // update code
  this->code_ += 1;
  this->save_code_(this->save_immediately_);

  // send frame
  auto call = this->tx_->transmit();
  remote_base::RemoteTransmitData *dst = call.get_data();
  dst->item(9415, 9565);
  dst->space(80000);
  for (uint32_t i = 0; i < (repeat + 1); i++) {
    // hardware sync, two sync for the first frame, seven for the following ones
    uint32_t syncs = (i == 0) ? 2 : 7;
    for (uint32_t j = 0; j < syncs; j++) {
      dst->item(SYMBOL * 4, SYMBOL * 4);
    }

    // software sync
    dst->item(4550, SYMBOL);

    // data
    for (uint8_t byte : frame) {
      for (uint32_t j = 0; j < 8; j++) {
        if ((byte & 0x80) != 0) {
          dst->space(SYMBOL);
          dst->mark(SYMBOL);
        } else {
          dst->mark(SYMBOL);
          dst->space(SYMBOL);
        }
        byte <<= 1;
      }
    }

    // inter frame silence
    dst->space(415);
    if (i < repeat) {
      dst->space(30000);
    }
  }
  call.perform();
}

bool SomfyComponent::on_receive(remote_base::RemoteReceiveData data) {
  uint8_t sync_count = 0;
  while (data.is_valid()) {
    while (data.expect_item(SYMBOL * 4, SYMBOL * 4)) {
      sync_count++;
    }
    if (sync_count >= 2 && data.expect_mark(4550)) {
      break;
    }
    sync_count = 0;
    data.advance();
  }
  if (sync_count < 2) {
    return true;
  }
  data.expect_space(SYMBOL);

  uint8_t frame[7];
  for (uint8_t &byte : frame) {
    for (uint32_t i = 0; i < 8; i++) {
      byte <<= 1;
      if (data.expect_mark(SYMBOL) || data.expect_mark(SYMBOL * 2)) {
        data.expect_space(SYMBOL);
        byte |= 0;
      } else if (data.expect_space(SYMBOL) || data.expect_space(SYMBOL * 2)) {
        data.expect_mark(SYMBOL);
        byte |= 1;
      } else {
        return true;
      }
    }
  }

  for (uint8_t i = 6; i >= 1; i--) {
    frame[i] ^= frame[i - 1];
  }

  uint8_t crc = 0;
  for (uint8_t i = 0; i < 7; i++) {
    crc ^= frame[i];
    crc ^= frame[i] >> 4;
  }
  if ((crc & 0xF) == 0) {
    uint8_t command = frame[1] >> 4;
    uint16_t code = (frame[2] << 8) | frame[3];
    uint32_t address = (frame[4] << 16) | (frame[5] << 8) | frame[6];
    ESP_LOGD(TAG, "Received: command: %" PRIx8 ", code: %" PRIu16 ", address %" PRIx32,
             command, code, address);
    if (command == SOMFY_SENSOR) {
      for (auto *sensor : this->sensors_) {
        sensor->update_windy(address, (code & 1) != 0);
        sensor->update_sunny(address, (code & 2) != 0);
      }
    }
    this->command_callback_.call(address, command, code);
  }

  return true;
}

}  // namespace somfy
}  // namespace esphome
