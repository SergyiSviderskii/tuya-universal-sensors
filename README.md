# 💧👁️ tuya-universal-sensors
**Universal ESPHome C++ custom component for TuyaMCU v0 battery-powered water leak and PIR sensors.**

Supports **ESP8266** (`TYWE3S`) and **BK7231N** (`CBU`) via **LibreTiny**.

Fixes critical issues that break UART communication on battery-powered Tuya devices:
- Beken bootloader serial noise (garbage bytes on cold boot)
- Grouped and fragmented frame handling within a 4–5s wakeup window
- Two-way PIR sensitivity and hold-time parameter sync (`0x10` stream status) on BK7231N

> ⚠️ **Important Hardware Note:**  
> If a device behaves erratically after initial flashing, or if a button-triggered OTA attempt fails and the device does not recover on its own, a **manual power cycle is required**. Remove the batteries and wait for all capacitors on the board to fully discharge. To speed up the discharge, you can briefly short the power input pads with tweezers or a jumper wire. Once fully discharged, reinsert the batteries — the device will boot cleanly and enter the correct operating mode.

## 🚀 Why This Component?

Battery-powered Tuya sensors wake up for only 4–5 seconds per event. In this ultra-short window, any UART instability, bootloader noise, or frame parsing error breaks communication. This component was built specifically to survive that window.

Key advantages:
- **UART protocol repair**: reconstructs fragmented or concatenated TuyaMCU data frames.
- **Noise suppression**: filters Beken bootloader garbage and cleans GPIO lines before UART starts.
- **Universal codebase**: one component, three devices, shared `.cpp`/`.h` files.
- **OTA for ultra-low-power devices**: uses a physical button to keep Wi‑Fi powered for 60–180s for wireless updates.
- **MQTT-ready**: integrates with Home Assistant via MQTT with retained settings support.

## 📋 Table of Contents

- [Features](#features)
- [Tested Devices](#tested-devices)
- [Quick Start](#quick-start)
- [Environment & Build Target](#environment--build-target)
- [First-Time Flashing (Flashing “By Wire”)](#first-time-flashing-flashing-by-wire)
- [Device Reset & OTA Firmware Update Logic](#device-reset--ota-firmware-update-logic)
- [Device-Specific Notes](#device-specific-notes)
- [Repository Structure](#repository-structure)
- [How It Works](#how-it-works)
- [Troubleshooting](#troubleshooting)
- [How to Use as an External Component](#how-to-use-as-an-external-component)

## ✨ Features

- **UART protocol repair** — reconstructs TuyaMCU data frames that arrive fragmented or concatenated due to the low-power wakeup cycle.
- **Beken bootloader noise filter** — strips garbage bytes injected by the BK7231N bootloader on cold boot, which corrupt the first UART frames.
- **Port noise suppression** — cleans GPIO lines and clears serial buffer garbage during `setup()` before UART communication begins.
- **PIR parameter sync (BK7231N)** — synchronizes sensitivity (DP 9) and hold time (DP 10) via MQTT (`0x10` stream command).
- **Battery-compatible** — designed for devices where the Wi‑Fi module is fully unpowered between events (4–5s active window).
- **OTA support** — wireless firmware updates via physical button override (no disassembly needed after initial flash).
- **Universal codebase** — one component, three devices, shared `.cpp` / `.h` files.

## 🧪 Tested Devices

| Device | MCU | Wi‑Fi Module | Protocol | Battery Monitoring |
|--------|-----|-------------|----------|-------------------|
| Tuya water leak sensor (battery) | TuyaMCU v0 | TYWE3S (ESP8266) | UART 9600 8N1 | Voltage divider (internal ADC) |
| Tuya PIR motion sensor (battery) | TuyaMCU v0 | TYWE3S (ESP8266) | UART 9600 8N1 | TuyaMCU DP report + VCC ADC |
| Tuya PIR motion sensor (battery) | TuyaMCU v0 | CBU (BK7231N) | UART 9600 8N1 | TuyaMCU DP report (DP 4 direct %) |

> **Note:** Any TuyaMCU v0 battery device using the `55 AA` frame protocol over UART at 9600 baud should be compatible. Untested devices may require minor DP‑ID adjustments in the configuration.

## ⚡ Quick Start

1. Clone the repo and pick the config matching your hardware (`ESP8266` or `BK7231N`).
2. Fill in your variables: device name, static IP, MQTT broker, Wi‑Fi credentials.
3. Flash the device:
   - **ESP8266**: `esptool.py --port /dev/ttyUSB0 write_flash 0x0 firmware.bin`
   - **BK7231N**: `ltchiptool flash firmware.bin` or the **LibreTiny**.
4. Restore UART TX/RX lines between TuyaMCU and Wi‑Fi chip.
5. Use the reset button to open the OTA window for future updates.

## 🔧 Environment & Build Target

This component has been verified and compiled using the production release of ESPHome:

- **ESPHome Version:** `2026.11.2` (verified)

## ⚡ First-Time Flashing (Flashing “By Wire”)

Battery-powered devices keep the Wi‑Fi module completely powered down until a physical sensor event or button press occurs. Performing the initial firmware installation requires temporary hardware modifications:

1. **Isolate the MCU:** Disconnect or desolder the `TX` and `RX` lines between the TuyaMCU and the Wi‑Fi module (`TYWE3S` or `CBU`) to prevent serial bus contention during programming.
2. **Apply Stable External Power:** Provide a solid, continuous `3.3V` power supply directly to the Wi‑Fi chip from your USB‑to‑UART adapter (ensure common ground `GND`). Do not rely on the device’s battery lines during this stage.
3. **Flash the Binary:** Use your standard serial flashing utility:
   - **ESP8266:** `esptool.py --port /dev/ttyUSB0 write_flash 0x0 firmware.bin`
   - **BK7231N:** `ltchiptool flash firmware.bin` or the **LibreTiny**.
4. **Restore the Bus:** Once successfully flashed, reconnect the UART lines back to the TuyaMCU.

## 🔘 Device Reset & OTA Firmware Update Logic

Once the device is assembled and running on battery power, it is impossible to flash it over‑the‑air (OTA) under normal operation because the chip cuts its own power line within **4–5 seconds**.

To bypass this and push updates wirelessly, use the **physical reset / pairing button**:

1. **Trigger the timeout loop:** Press and hold the physical button inside the device until the status LEDs begin to blink rapidly.
2. **MCU hold‑on state:** The TuyaMCU detects this hardware override sequence and enters an autoconfiguration / pairing mode. Instead of shutting down after 4 seconds, the MCU will force‑keep the Wi‑Fi chip powered on for approximately **60–180 seconds**, waiting for a network handshake.
3. **Executing OTA:** Within this window, initiate the wireless ESPHome OTA update process.
4. **Automatic reboot:** If the OTA fails or times out, the device will automatically reboot after the pairing window expires, cut the power rail, and return to its ultra‑low‑power event‑driven sleep routine.

### Button Sequence

- **First press** → OTA mode (LEDs blinking) — flash wirelessly within ~1–3 minutes.
- **Second press** → full device reset.
## 🔩 Device-Specific Notes

### PIR Motion Sensor (ESP8266 / TYWE3S)

- **Static IP is mandatory.** The firmware uses static IP addresses — this is the most reliable approach for battery‑powered devices where DHCP lease times are unpredictable.
- **OTA procedure:** Press and hold the reset button → LEDs start blinking → OTA window opens for ~1 minute. Flash wirelessly within this window.
- **MQTT hostname over IP:** In the MQTT configuration, use the broker hostname (e.g., `homeassistant.local`) instead of a raw IP address. Hostname resolution is faster and more reliable than direct IP for these battery devices due to the short wakeup window and ARP/MQTT handshake timing.
- **Button sequence:** First press → OTA mode (blinking). Second press → full device reset.

### Water Leak Sensor (ESP8266 / TYWE3S)

- **Static IP** — same as PIR, static addressing is used in firmware for reliability.
- **OTA procedure:** Identical to PIR — press reset button → blinking → flash OTA within ~1 minute.
- **Battery monitoring via voltage divider:** The water leak sensor outputs a constant voltage from the battery line, and the TuyaMCU always reports 100% battery. To get a real battery reading, a hardware voltage divider (**100 kΩ** high side and **47 kΩ** low side) feeds the ESP8266 ADC pin (`A0`), producing a measurable ~1V range reflecting the actual battery level.
- **Divider is optional:** If you prefer not to solder a divider, you can modify the configuration to read `VCC` directly or rely on the MCU-reported enum status.
- **Scheduled battery check reminder:** Since a water leak sensor remains idle for months, a dedicated text sensor pushes a `"Battery check date"` trigger to Home Assistant when woken up. A Home Assistant automation records the date as a retained MQTT message and sends a scheduled reminder (e.g., every 6 or 12 months) to physically press the sensor button and verify the battery under load.
- **Button sequence:** First press → OTA mode (blinking). Second press → full device reset.

### PIR Motion Sensor (BK7231N / CBU)

- **PIR Sensitivity & Hold Time Sync (`0x10` stream command):** Supports two-way synchronization of PIR sensitivity (**DP 9**: Low / Medium / High) and hold time (**DP 10**: 30s / 60s / 120s) via retained MQTT topics (`cmd/sensitivity` and `cmd/hold_time`). If the MQTT cache is empty on boot, the MCU safely falls back to its stored defaults.
- **MQTT by IP only:** Unlike the ESP8266 variant where a hostname (`homeassistant.local`) works faster, the BK7231N module requires a **direct IP address** for the MQTT broker. Using a hostname causes significant slowdowns due to DNS resolution overhead in the LibreTiny stack during the short 4–5 second wakeup window.
- **Initial flashing:** Requires `ltchiptool` or the **LibreTiny**.
- **Bootloader serial noise filtering** is especially important on this platform — see [How It Works](#how-it-works).
- **OTA and reset logic:** Press reset button → blinking → flash OTA within ~1–3 minutes (`0x03` command with `{0x02}` acknowledgment).

## 📁 Repository Structure

This component follows the **standard ESPHome external component** layout. All three device configurations and Home Assistant automation/MQTT examples are included — simply choose the profile matching your hardware, fill in your secrets (device name, static IP, MQTT broker, Wi‑Fi credentials), and flash.

> **Logs Note:** The repository includes both legacy and updated UART exchange logs, demonstrating the full wakeup timeline, DP 9/10 parameter synchronization on BK7231N, and OTA/Reset triggers across all three supported devices.

## How It Works

### Universal Protocol Initialization

The component uses a **heartbeat‑first** initialization sequence with automatic fallback:

1. **Heartbeat (`0x00`)** — on each wakeup, the component sends a heartbeat frame to the TuyaMCU. If the MCU responds, initialization proceeds immediately to `PRODUCT_QUERY`.
2. **Product query fallback (`0x01`)** — some low-power MCUs ignore the initial heartbeat (`0x00`) on cold boot. If no response arrives within `300 ms`, the state machine automatically switches to `PRODUCT_QUERY` (`0x01`) to request the device product key and continue the handshake.
3. Both paths are handled seamlessly within a single unified state machine across ESP8266 and BK7231N devices.

### Port Noise Suppression (Unified Setup)

During `setup()`, the component cleans the UART TX line before protocol communication begins:
- **ESP8266:** flushes boot ROM garbage on `UART0` by writing dummy bytes (`0x00`, `0xFF`) directly to the hardware register.
- **BK7231N:** holds `TX1` (pin 11) `LOW` then `HIGH` to clear Beken bootloader noise, then restores the hardware UART alternate function.

### Frame Accumulation & Wakeup Window Handling

Battery devices wake for only 4–5 seconds, during which the TuyaMCU may send multiple `0x05` datapoint frames back-to-back or sequentially:
1. The parser accumulates incoming bytes into `rx_message_`, validating the `0x55 0xAA` sync header, payload length, and modulo-256 checksum.
2. Each valid frame is dispatched immediately to `handle_command_()` without dropping subsequent frames in the burst.
3. Diagnostic timeline logs (when `logger` level is enabled) capture exact millisecond timestamps for every `[Sending]` and `[Received]` frame and clear the buffer cleanly at the end of the cycle.

## Troubleshooting

| Symptom | Cause | Solution |
|---------|-------|----------|
| No data in Home Assistant | TX/RX lines not restored after flashing | Double‑check soldering on UART lines and verify SMD power/pull-up resistors |
| Device behaves erratically after flashing | Residual charge in capacitors | Remove batteries, discharge capacitors (short power pads if needed), reinsert batteries |
| OTA fails and device does not recover | OTA window expired without clean reboot | Power-cycle the device (remove batteries, wait for discharge, reinsert) |
| Water leak sensor always reports 100% battery | TuyaMCU does not provide real battery data | Install a 100 kΩ / 47 kΩ voltage divider on `A0`, or reconfigure ADC to read `VCC` |
| Garbage in logs on BK7231N | Bootloader noise not filtered | Ensure you're using the latest component build |
| OTA fails after 60s | Window expired before upload completed | Reduce binary size or ensure strong Wi‑Fi signal |
| Device not detected after battery replacement | TuyaMCU needs full power cycle | Remove batteries for 10s, then reinsert |
| BK7231N extremely slow over MQTT | Hostname used instead of IP | Switch MQTT broker config to direct IP address |
| ESP8266 slow over MQTT | IP address used instead of hostname | Use broker hostname (e.g., `homeassistant.local`) instead |

## How to Use as an External Component

### Alternative: Remote Installation via GitHub Packages (No Manual File Copying)

Note: All three device profiles share the exact same universal configuration file (house-bathhouse.yaml), which automatically adapts to the selected hardware based on the substitutions block.

Instead of manually copying folders to `/config/esphome/`, you can pull the configuration and custom component directly from this GitHub repository. 

Create a new device in ESPHome, make sure all required keys from `secrets.yaml` are added to your local `/config/esphome/secrets.yaml`, and paste the following configuration:

```yaml
substitutions:
  hostname: "pir-free-tuwe3s" 
  password_ota: " "  
  #key_api: " "
  installation_area: "house - "
  static_ip: 192.168.0.0 # Set the IP address
  board: "board-tuya-tuwe3s"
  device_http: "pir-tuya-tuwe3s"

packages:
  sensor_base:
    url: https://github.com/SergyiSviderskii/tuya-universal-sensors.git
    ref: main
    files:
      - device/pir-water-leak-uart-tuya-mqtt/house-bathhouse.yaml 
    refresh: 1d  # Use 'never' to lock the version, or '1d' to check for updates daily
```

```yaml
substitutions:
  hostname: "pir-free-cbu" 
  password_ota: "" 
  installation_area: "house - "
  #key_api: ""  
  static_ip: 192.168.0.0  # Set the IP address
  board: "board-tuya-cbu"
  device_http: "pir-board-tuya-cbu"


packages:
  sensor_base:
    url: https://github.com/SergyiSviderskii/tuya-universal-sensors.git
    ref: main
    files:
      - device/pir-water-leak-uart-tuya-mqtt/house-bathhouse.yaml 
    refresh: 1d  # Use 'never' to lock the version, or '1d' to check for updates daily
```

```yaml
substitutions:
  hostname: "leak-free-tywe3s"  
  #password_ota: ""
  #key_api: ""
  installation_area: "house - "
  static_ip: 192.168.0.0 # Set the IP address
  board: "board-tuya-tuwe3s"
  device_http: "leak-tuya-tuwe3s"


packages:
  sensor_base:
    url: https://github.com/SergyiSviderskii/tuya-universal-sensors.git
    ref: main
    files:
      - device/pir-water-leak-uart-tuya-mqtt/house-bathhouse.yaml 
    refresh: 1d  # Use 'never' to lock the version, or '1d' to check for updates daily   
```
> **Home Assistant MQTT Select Entities:** Ready-to-use MQTT `select` entity configurations for controlling **Hold Time** and **Sensitivity** on **BK7231N (CBU)** sensors are also included in the repository's Home Assistant configuration folder.

---

### Note on Configuration & Flashing

The configuration of the header files and the firmware flashing process are identical across all my repositories. You can find a detailed step-by-step guide in my [Thermostat HY02B05 Repository](https://github.com/SergyiSviderskii/THERMOSTAT-HY02B05-TYUA-PROTOCOL---VERSION-1-ESPHOME-HOMEASSISTANT).

Additionally, hardware connection and flashing details for all devices listed here can be found in the official [ESPHome Documentation](https://esphome.io). All device names provided correspond to the actual manufacturer model names.

> **OTA Password Note:** To ensure over-the-air (OTA) updates work properly, note that the OTA password setting (`password_ota`) is enabled (uncommented) by default in the configuration file. If you prefer not to use it, simply comment it out. I keep this feature active as a useful carryover from earlier ESPHome versions—it provides an extra layer of safety to prevent accidentally flashing the wrong firmware when managing multiple identical devices in the same home.


