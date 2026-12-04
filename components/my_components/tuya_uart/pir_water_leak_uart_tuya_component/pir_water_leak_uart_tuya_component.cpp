// PIR and Water-Leak Sensor Component for Tuya Low-Power MCU (TYWE3S / CBU)
#include "esphome/core/log.h"
#include "esphome/core/helpers.h"
#include "esphome/core/alloc_helpers.h"
#include "esphome/components/wifi/wifi_component.h"
#include "pir_water_leak_uart_tuya_component.h"

#ifdef USE_ESP8266
extern "C" {
  #include <ets_sys.h>
  // Explicitly declare SDK function signature
  void uart_tx_one_char(uint8_t uart_no, uint8_t data);
}
#define UART0 0
#endif

namespace esphome {
namespace pir_water_leak_uart_tuya_component {

static const char *const TAG = "tuya";
static const int COMMAND_DELAY = 10;
static const int RECEIVE_TIMEOUT = 300;
static const int MAX_RETRIES = 5;

#if defined(USE_BK72XX) || defined(LT_BK7231N)
static const uint8_t PIR_SENSITIVITY_DP = 9;
static const uint8_t PIR_TIME_DP        = 10;
#endif

void TuComponent::setup() {
#ifdef USE_ESP8266
  // 1. Send 0x00 directly to UART0 register
  uart_tx_one_char(UART0, 0x00);
  delay(20);

  // 2. Send 0xFF directly to UART0 register
  uart_tx_one_char(UART0, 0xFF);
  delay(10);
#endif

#if defined(USE_BK72XX) || defined(LT_BK7231N)
  const uint8_t bk_tx_pin = 11;

  // 1. Hold TX line to flush Beken bootloader garbage
  pinMode(bk_tx_pin, OUTPUT);
  digitalWrite(bk_tx_pin, LOW);
  delay(100);

  digitalWrite(bk_tx_pin, HIGH);
  delay(20);

  // 2. Restore UART1 alternate function on pins 10 and 11
  #if defined(LT_BK7231N)
  Serial1.begin(115200);
  #endif
#endif

  this->send_empty_command_(TuyaCommandType::HEARTBEAT);
}

void TuComponent::loop() {
  while (this->available()) {
    uint8_t c;
    this->read_byte(&c);
    this->handle_char_(c);
  }
  process_command_queue_();
}

void TuComponent::handle_char_(uint8_t c) {
  this->rx_message_.push_back(c);
  if (!this->validate_message_()) {
    this->rx_message_.clear();
  } else {
    last_rx_char_timestamp_ = millis();
  }
}

bool TuComponent::validate_message_() {
  uint32_t at = this->rx_message_.size() - 1;
  auto *data = &this->rx_message_[0];
  uint8_t new_byte = data[at];

  // Byte 0: HEADER1 (always 0x55)
  if (at == 0)
    return new_byte == 0x55;
  // Byte 1: HEADER2 (always 0xAA)
  if (at == 1)
    return new_byte == 0xAA;

  // Byte 2: VERSION, Byte 3: COMMAND
  uint8_t version = data[2];
  if (at == 2)
    return true;
  uint8_t command = data[3];
  if (at == 3)
    return true;

  // Byte 4: LENGTH1, Byte 5: LENGTH2
  if (at <= 5) {
    return true;
  }

  uint16_t length = (uint16_t(data[4]) << 8) | (uint16_t(data[5]));

  // Wait until all data is read
  if (at - 6 < length)
    return true;

  // Byte 6+LEN: CHECKSUM - sum of all bytes (including header) modulo 256
  uint8_t rx_checksum = new_byte;
  uint8_t calc_checksum = 0;
  for (uint32_t i = 0; i < 6 + length; i++)
    calc_checksum += data[i];

  if (rx_checksum != calc_checksum) {
    return false;
  }

  // Valid message
  const uint8_t *message_data = data + 6;

#ifdef ENABLE_DIAGNOSTICS
  UartFrame local_frame;
  local_frame.g_init = this->init_state_;
  local_frame.g_time = millis();
  local_frame.g_delay = rx_message_;
  local_frame.g_inout = "Received";

  this->g_1_.push_back(local_frame);
#endif

  this->handle_command_(command, version, message_data, length);

  // Return false to reset rx buffer
  return false;
}

#if defined(USE_BK72XX) || defined(LT_BK7231N)
void TuComponent::append_dp_(std::vector<uint8_t> &payload, uint8_t id,
                             TuyaDatapointType type, const uint8_t *data, size_t n) {
  payload.push_back(id);
  payload.push_back((uint8_t) type);
  payload.push_back(0x00);        // Length high byte
  payload.push_back((uint8_t) n); // Length low byte
  payload.insert(payload.end(), data, data + n);
}
#endif

void TuComponent::handle_command_(uint8_t command, uint8_t version, const uint8_t *buffer, size_t len) {
  TuyaCommandType command_type = (TuyaCommandType) command;

  if (this->expected_response_.has_value() && this->expected_response_ == command_type) {
    this->expected_response_.reset();
    this->command_queue_.erase(command_queue_.begin());
    this->init_retries_ = 0;
  }

  switch (command_type) {
    case TuyaCommandType::HEARTBEAT: {
      this->init_state_ = TuyaInitState::INIT_PRODUCT;
      this->send_empty_command_(TuyaCommandType::PRODUCT_QUERY);
      break;
    }

    case TuyaCommandType::PRODUCT_QUERY: {
      // Check if payload is a valid printable string
      bool valid = true;
      for (size_t i = 0; i < len; i++) {
        if (!std::isprint(buffer[i])) {
          valid = false;
          break;
        }
      }
      if (valid) {
        this->product_ = std::string(reinterpret_cast<const char *>(buffer), len);
      } else {
        this->product_ = R"({"p":"INVALID"})";
      }

      this->init_state_ = TuyaInitState::INIT_CONF;
      this->send_command_(TuyaCommand{.cmd = TuyaCommandType::CONF_QUERY, .payload = std::vector<uint8_t>{0x02}});
      break;
    }

    case TuyaCommandType::CONF_QUERY: {
      if (this->init_state_ == TuyaInitState::INIT_CONF && this->flag_config_ == 2 &&
          set_flag_conect_mqtt && !set_flag_conect_wifi) {
        this->init_state_ = TuyaInitState::INIT_DATAPOINT;
        this->flag_config_ += 1;
      }

      if (this->init_state_ == TuyaInitState::INIT_CONF && this->flag_config_ == 1) {
        this->flag_config_ += 1;
      }

      if (this->init_state_ == TuyaInitState::INIT_CONF && this->flag_config_ == 0) {
        this->flag_config_ += 1;
        this->send_command_(TuyaCommand{.cmd = TuyaCommandType::CONF_QUERY, .payload = std::vector<uint8_t>{0x03}});
      }
      break;
    }

    case TuyaCommandType::WIFI_RESET: {
      if (this->init_state_ == TuyaInitState::INIT_WIFI_RESET) {
        ESP_LOGE(TAG, "=========RESET=========");
        ESP_LOGE(TAG, "[Received] <-----  [%s] [%u] Time: %lu ms",
                 format_hex_pretty(this->rx_message_).c_str(),
                 static_cast<uint8_t>(this->init_state_),
                 (unsigned long) millis());

        get_restart_swith_factory = true;
      }

#if defined(USE_BK72XX) || defined(LT_BK7231N)
      this->init_state_ = TuyaInitState::INIT_WIFI_OTA;
      ESP_LOGE(TAG, "=========OTA=========");

      // Reply to MCU to acknowledge receipt
      this->send_command_(TuyaCommand{.cmd = TuyaCommandType::WIFI_RESET, .payload = std::vector<uint8_t>{0x02}});
#endif
      break;
    }

    case TuyaCommandType::WIFI_OTA: {
      if (this->init_state_ == TuyaInitState::INIT_WIFI_OTA) {
        this->init_state_ = TuyaInitState::INIT_WIFI_RESET;
      } else {
        this->init_state_ = TuyaInitState::INIT_WIFI_OTA;
        ESP_LOGE(TAG, "=========OTA=========");
        ESP_LOGE(TAG, "[Received] <-----  [%s] [%u] Time: %lu ms",
                 format_hex_pretty(this->rx_message_).c_str(),
                 static_cast<uint8_t>(this->init_state_),
                 (unsigned long) millis());
      }
      break;
    }

    case TuyaCommandType::DATAPOINT_REPORT: {
      this->handle_datapoints_(buffer, len);

      if (this->init_state_ == TuyaInitState::INIT_DATAPOINT) {
        this->send_command_(TuyaCommand{.cmd = TuyaCommandType::DATAPOINT_REPORT, .payload = std::vector<uint8_t>{0x00}});
      }

      if (this->init_state_ == TuyaInitState::INIT_DONE) {
#ifdef ENABLE_DIAGNOSTICS
        this->flag_log_ = true;
#endif
        this->send_command_(TuyaCommand{.cmd = TuyaCommandType::DATAPOINT_REPORT, .payload = std::vector<uint8_t>{0x00}});
      }
      break;
    }

#if defined(USE_BK72XX) || defined(LT_BK7231N)
    case TuyaCommandType::WIFI_STREAM_STATUS: { // Received 0x10 from MCU --> BK7231
      std::vector<uint8_t> payload;

      if (this->is_mqtt_settings_ready() &&
          this->pir_time_sensor_ != nullptr &&
          this->pir_sensitivity_sensor_ != nullptr) {
        payload.push_back(0x01); // Success
        payload.push_back(2);    // DP count

        append_dp_(payload, PIR_SENSITIVITY_DP, TuyaDatapointType::ENUM, &this->target_sens_val_, 1);
        append_dp_(payload, PIR_TIME_DP, TuyaDatapointType::ENUM, &this->target_time_val_, 1);
      } else {
        payload.push_back(0x01); // Success, cache is empty
        payload.push_back(0x00);
      }

      this->send_command_(TuyaCommand{.cmd = TuyaCommandType::WIFI_STREAM_STATUS, .payload = payload});
      break;
    }
#endif

    default:
      break;
  }
}

void TuComponent::process_command_queue_() {
  uint32_t now = millis();
  uint32_t delay = now - this->last_command_timestamp_;

  if (now - this->last_rx_char_timestamp_ > RECEIVE_TIMEOUT) {
    this->rx_message_.clear();
  }

  if (set_flag_conect_wifi && set_flag_conect_mqtt) {
    set_flag_conect_wifi = false;
    this->command_queue_.push_back(TuyaCommand{.cmd = TuyaCommandType::CONF_QUERY, .payload = std::vector<uint8_t>{0x04}});
  }

  if (this->expected_response_.has_value() && delay > RECEIVE_TIMEOUT) {
    this->expected_response_.reset();
    if (this->init_state_ != TuyaInitState::INIT_DONE && this->init_state_ != TuyaInitState::INIT_WIFI_OTA) {
      if (++this->init_retries_ >= MAX_RETRIES) {
        ESP_LOGE(TAG, "Initialization failed at init_state %u", static_cast<uint8_t>(this->init_state_));
        this->command_queue_.erase(command_queue_.begin());
        this->init_retries_ = 0;
      }
      if (this->init_state_ == TuyaInitState::INIT_HEARTBEAT || this->init_state_ == TuyaInitState::INIT_PRODUCT) {
        this->command_queue_.clear();
        if (this->init_state_ == TuyaInitState::INIT_HEARTBEAT) {
          this->init_state_ = TuyaInitState::INIT_PRODUCT;
          this->command_queue_.push_back(TuyaCommand{.cmd = TuyaCommandType::PRODUCT_QUERY, .payload = std::vector<uint8_t>{}});
        } else {
          this->init_state_ = TuyaInitState::INIT_HEARTBEAT;
          this->command_queue_.push_back(TuyaCommand{.cmd = TuyaCommandType::HEARTBEAT, .payload = std::vector<uint8_t>{}});
        }
      }
    } else {
      this->command_queue_.erase(command_queue_.begin());
    }
  }

  if (delay > COMMAND_DELAY && !this->command_queue_.empty() && this->rx_message_.empty() &&
      !this->expected_response_.has_value()) {
    this->send_raw_command_(command_queue_.front());
    if (!this->expected_response_.has_value())
      this->command_queue_.erase(command_queue_.begin());
  }
}

void TuComponent::send_command_(const TuyaCommand &command) {
  command_queue_.push_back(command);
  process_command_queue_();
}

void TuComponent::send_empty_command_(TuyaCommandType command) {
  send_command_(TuyaCommand{.cmd = command, .payload = std::vector<uint8_t>{}});
}

void TuComponent::send_raw_command_(TuyaCommand command) {
  uint8_t len_hi = (uint8_t)(command.payload.size() >> 8);
  uint8_t len_lo = (uint8_t)(command.payload.size() & 0xFF);
  uint8_t version = 0;
  this->last_command_timestamp_ = millis();

  switch (command.cmd) {
    case TuyaCommandType::HEARTBEAT:
      this->expected_response_ = TuyaCommandType::HEARTBEAT;
      break;
    case TuyaCommandType::PRODUCT_QUERY:
      this->expected_response_ = TuyaCommandType::PRODUCT_QUERY;
      break;
    case TuyaCommandType::CONF_QUERY:
      this->expected_response_ = TuyaCommandType::CONF_QUERY;
      break;
    case TuyaCommandType::DATAPOINT_REPORT:
      break;
    case TuyaCommandType::WIFI_STREAM_STATUS:
      break;
    case TuyaCommandType::WIFI_RESET:
      this->expected_response_ = TuyaCommandType::WIFI_RESET;
      break;
    default:
      break;
  }

  // 1. Precalculate frame checksum
  uint8_t checksum = 0x55 + 0xAA + (uint8_t) command.cmd + len_hi + len_lo;
  for (auto &data : command.payload)
    checksum += data;

  // 2. Assemble monolithic TX buffer for physical UART write
  std::vector<uint8_t> tx_buffer;
  tx_buffer.reserve(7 + command.payload.size());

  tx_buffer.insert(tx_buffer.end(), {0x55, 0xAA, version, (uint8_t) command.cmd, len_hi, len_lo});
  if (!command.payload.empty()) {
    tx_buffer.insert(tx_buffer.end(), command.payload.begin(), command.payload.end());
  }
  tx_buffer.push_back(checksum);

#ifdef ENABLE_DIAGNOSTICS
  UartFrame local_frame;
  local_frame.g_init = this->init_state_;
  local_frame.g_time = millis();
  local_frame.g_delay = tx_buffer;
  local_frame.g_inout = "Sending";
  this->g_1_.push_back(local_frame);

  if (this->flag_log_) {
    std::string dump;
    dump.reserve(this->g_1_.size() * 75 + 256);
    dump += "\n=== MCU EXCHANGE TIMELINE === Time: " + std::to_string(millis()) + " ms\n";

    if (!this->g_1_.empty()) {
      static const char hex_chars[] = "0123456789ABCDEF";
      for (const auto &frame : this->g_1_) {
        dump += (frame.g_inout == "Sending") ? "  [Sending]  -----> [" : "  [Received] <----- [";
        for (uint8_t byte : frame.g_delay) {
          dump.push_back(hex_chars[(byte >> 4) & 0x0F]);
          dump.push_back(hex_chars[byte & 0x0F]);
          dump.push_back(' ');
        }
        dump += "] [" + std::to_string(static_cast<uint8_t>(frame.g_init)) + "] Time: " + std::to_string(frame.g_time) + " ms\n";
      }
      this->g_1_.clear();
      this->g_1_.shrink_to_fit();
      dump += "=== Diagnostic buffer cleared === ----Time: " + std::to_string(millis()) + " ms\n";
    } else {
      dump += "Exchange buffer is empty.\n";
    }

    if (this->flag_battery_ == 1) {
      dump += "--- ESP8266 Battery calculated: " + std::to_string(this->final_percent_) + "% ---[" +
              std::to_string(static_cast<uint8_t>(this->flag_battery_init_)) + "] Time: " +
              std::to_string(this->flag_battery_timestamp_) + " ms\n";
      this->flag_battery_ = 0;
    }
    if (this->flag_battery_ == 2) {
      dump += "--- BK7231 Battery (DP4) direct value: " + std::to_string(this->final_percent_) + "% ---[" +
              std::to_string(static_cast<uint8_t>(this->flag_battery_init_)) + "] Time: " +
              std::to_string(this->flag_battery_timestamp_) + " ms\n";
      this->flag_battery_ = 0;
    }

    ESP_LOGE(TAG, "%s", dump.c_str());
  }
#endif

  if (command.cmd == TuyaCommandType::DATAPOINT_REPORT && this->init_state_ == TuyaInitState::INIT_DONE) {
    delay(80);
  }

  // 3. Transmit frame over hardware UART
  this->write_array(tx_buffer.data(), tx_buffer.size());
  this->flush();
}

void TuComponent::handle_datapoints_(const uint8_t *buffer, size_t len) {
  size_t index = 0;

  while (index + 4 <= len) {
    TuyaDatapoint datapoint{};
    datapoint.id = buffer[index];
    datapoint.type = (TuyaDatapointType) buffer[index + 1];

    size_t data_size = (buffer[index + 2] << 8) + buffer[index + 3];
    const uint8_t *data = buffer + index + 4;

    if (index + 4 + data_size > len) {
      return;
    }

    datapoint.len = data_size;

    switch (datapoint.type) {
      // ==========================================
      // DATA TYPE: ENUM
      // ==========================================
      case TuyaDatapointType::ENUM: {
        if (data_size == 1) {
          datapoint.value_enum = data[0];
#ifdef USE_ESP8266
          // --- ESP8266 (TYWE3S) PROCESSING ---
          if (datapoint.id == 1) {
            bool is_active = (datapoint.value_enum == 0x01 || datapoint.value_enum == 0x02);
            if (this->pir_leak_sensor_ptr_ != nullptr)
              this->pir_leak_sensor_ptr_->publish_state(!is_active);
          }

          // DP3: Battery status for ESP8266
          if (datapoint.id == 3) {
            this->init_state_ = TuyaInitState::INIT_DONE;
            if (set_battery_adc.has_value()) {
              float adc_val = set_battery_adc.value();
              int final_percent = -1;

              switch (datapoint.value_enum) {
                case 0: if (adc_val > 1.5f) final_percent = (adc_val <= 3.2f) ? 0 : 25; break;
                case 1: final_percent = 50; break;
                case 2: final_percent = (adc_val < 1.5f) ? (int)(100 - ((1.0f - adc_val) / 0.205f * 100)) : 100; break;
                default: break;
              }

              if (final_percent >= 0 && this->battery_pir_leak_scale_ptr_ != nullptr) {
                this->battery_pir_leak_scale_ptr_->publish_state(final_percent);

#ifdef ENABLE_DIAGNOSTICS
                this->flag_battery_ = 1;
                this->flag_battery_timestamp_ = millis();
                this->final_percent_ = final_percent;
                this->flag_battery_init_ = this->init_state_;
#endif
              }
            }
          }
#endif

#if defined(USE_BK72XX) || defined(LT_BK7231N)
          // --- BK7231 (CBU) PROCESSING ---
          if (datapoint.id == 1) {
            bool is_active = (datapoint.value_enum == 0x01 || datapoint.value_enum == 0x02);
            if (this->pir_leak_sensor_ptr_ != nullptr)
              this->pir_leak_sensor_ptr_->publish_state(!is_active);
          }

          // DP9: PIR Sensitivity
          if (datapoint.id == 9 && this->pir_sensitivity_sensor_ != nullptr) {
            std::string sens_str = "Unknown";
            if (datapoint.value_enum == 0) sens_str = "🟢 Low";
            else if (datapoint.value_enum == 1) sens_str = "🟡 Medium";
            else if (datapoint.value_enum == 2) sens_str = "🔴 High";
            this->pir_sensitivity_sensor_->publish_state(sens_str);
            this->init_state_ = TuyaInitState::INIT_DONE;
          }

          // DP10: PIR Hold Time
          if (datapoint.id == 10 && this->pir_time_sensor_ != nullptr) {
            std::string time_str = "Unknown";
            if (datapoint.value_enum == 0) time_str = "⏱️ 30 sec";
            else if (datapoint.value_enum == 1) time_str = "⏲️ 60 sec";
            else if (datapoint.value_enum == 2) time_str = "🕒 120 sec";
            this->pir_time_sensor_->publish_state(time_str);
            this->init_state_ = TuyaInitState::INIT_DONE;
          }
#endif

        }
        break;
      }

      // ==========================================
      // DATA TYPE: INTEGER (Direct percentage value)
      // ==========================================
#if defined(USE_BK72XX) || defined(LT_BK7231N)
      case TuyaDatapointType::INTEGER: {
        // DP4: Direct battery percentage on BK7231
        if (datapoint.id == 4 && data_size == 4 && this->battery_pir_leak_scale_ptr_ != nullptr) {
          datapoint.value_uint = encode_uint32(data[0], data[1], data[2], data[3]);
          this->battery_pir_leak_scale_ptr_->publish_state(datapoint.value_uint);

#ifdef ENABLE_DIAGNOSTICS
          this->flag_battery_ = 2;
          this->flag_battery_timestamp_ = millis();
          this->final_percent_ = datapoint.value_uint;
          this->flag_battery_init_ = this->init_state_;
#endif
        }
        break;
      }
#endif

      default:
        break;
    }

    index += 4 + data_size;
  }
}

}  // namespace pir_water_leak_uart_tuya_component
}  // namespace esphome

