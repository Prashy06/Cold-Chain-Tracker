# Cold Chain Tracker — Edge Telemetry & Power-Aware Monitoring Node

**Document Version:** 0.5 (Alpha)  
**Target Hardware:** Silicon Labs SiWG917 Wireless MCU (`SIWG917M111MGTBA`, Board `BRD2605A`)  
**Core Framework:** Simplicity SDK 2025.6.3 / WiseConnect3 SDK 3.5.2 / FreeRTOS (CMSIS-OS2)  

---

## 1.0 Overview
This repository contains the embedded firmware for a **Cold Chain Tracker** wireless sensor node built on the Silicon Labs **SiWG917** SoC. The node is designed for battery- or supercapacitor-powered cold-chain logistics monitoring—waking periodically from deep sleep (PS2 / Deep Sleep Timer), acquiring ambient temperature and relative humidity from the onboard **Si70xx** I2C sensor, transmitting encrypted JSON telemetry over **Wi-Fi + MQTT over TLS 1.2** to a cloud broker (HiveMQ Cloud), persisting operational state in **NVM3** flash storage, and returning to a low-power sleep cycle.

The application runs inside a dedicated FreeRTOS task (`cold_chain`, 4096-byte stack, `osPriorityLow`) launched from `app_init()` in `app.c`, which drives a deterministic finite state machine (`application_manager_run()`) polled every `100 ms`.

### 1.1 Implementation Status
* **[COMPLETED] Core State Machine & FreeRTOS Task:** Deterministic 8-state FSM (`APP_BOOT` → `APP_CHECK_ENERGY` → `APP_CONNECT_WIFI` → `APP_READ_TEMPERATURE` → `APP_SEND_MQTT` → `APP_WAIT_MQTT_PUBLISH` → `APP_SAVE_CHECKPOINT` → `APP_SLEEP`) implemented in `Application/application_manager.c`.
* **[COMPLETED] Environmental Sensing (Si70xx):** Temperature and humidity acquisition via `Sensor/temperature_manager.c` and `Sensor/humidity_manager.c` over `I2C2`, with configurable cold-chain alert thresholds (`TEMP_ALERT_LOW_C = 0.0 °C`, `TEMP_ALERT_HIGH_C = 8.0 °C`).
* **[COMPLETED] Wi-Fi & TLS 1.2 MQTT Telemetry:** 2.4 GHz Wi-Fi client connectivity (`Network/wifi_manager.c`) with warm-restart NWP re-initialization handling, plus encrypted MQTT client (`Network/mqtt_manager.c`) with TLS 1.2, SNI, credential authentication, up to 5 connection retries, and end-to-end diagnostic summaries.
* **[COMPLETED] NVM3 Checkpointing & Deep Sleep (DST):** Persistent cycle/state checkpointing (`Storage/checkpoint_manager.c`) deferred until after Wi-Fi/NWP initialization (common-flash constraint), and 30-second Deep Sleep Timer (DST) power cycling (`Power/power_manager.c`, `Power/sleep_config.c`) with ROM retention wake diagnostics.
* **[IN PROGRESS / PLANNED] ADC Energy Monitoring:** Currently `APP_CHECK_ENERGY` and `Power/power_manager.c` (`POWER_PLACEHOLDER_MODE = 1`) use a placeholder `3.3 V` reading; wiring `ADC channel_1` (GPIO_30 divider) will enable live brownout-aware transmission gating (`POWER_LOW_THRESHOLD_V = 2.8 V`).
* **[IN PROGRESS / PLANNED] Mesh Command Dispatch:** `on_mqtt_command()` receives subscribed command payloads and logs/records `last_command_code`; full downstream command parsing and actuation are planned.

---

## 2.0 Key Features
* **Power-Aware Duty Cycling:** Sequences Wi-Fi bring-up, sensor polling, TLS MQTT publish, and clean Wi-Fi/NWP teardown before entering a 30-second (`WAKEUP_TIMER_SECONDS = 30U`) deep-sleep cycle.
* **Warm-Wake & Common-Flash Resilience:** Handles `SL_STATUS_ALREADY_INITIALIZED` on warm restarts by cleanly de-initializing and re-initializing the Wi-Fi network interface, and defers NVM3 flash initialization/loading until after Wi-Fi/NWP bring-up.
* **Persistent State Checkpointing:** Saves `node_id`, `cycle_count`, `last_state`, `last_temperature`, `last_voltage`, `last_command_code`, and `wakeup_from_sleep` in NVM3 across sleep/wake transitions.
* **Secure Cloud Telemetry:** Publishes structured JSON payloads (`{"temperature": <float>, "humidity": <float>}`) over MQTT/TLS 1.2 (port `8883`, SNI enabled, `isrgrootx1.pem` / `isrgrootx1.h` root CA) with Last Will & Testament (`offline` on status topic).
* **Cold-Chain Threshold Alerting:** Evaluates every temperature sample against the `0.0 °C` – `8.0 °C` cold-chain band and flags excursions immediately in serial diagnostics.
* **Built-In Diagnostics:** Includes `[MQTT_DIAG]` end-to-end connection/publish summary reporting and a naked ROM retention wake hook (`diagnostic_wake_hook`) with GPIO 15 pulse verification.

---

## 3.0 System Architecture & Pipeline

Each wake-to-sleep operational cycle executes sequentially across three functional stages:

```text
+-----------------------+      +-----------------------+      +-----------------------+
|   1. Wake & Sensing   | ---> |  2. Wi-Fi & MQTT/TLS  | ---> | 3. NVM3 & Deep Sleep  |
| (BOOT, Energy, Si70xx)|      |  (2.4GHz, Port 8883)  |      | (Checkpoint + 30s DST)|
|  [SENSOR: COMPLETED]  |      |  [FULLY IMPLEMENTED]  |      |  [FULLY IMPLEMENTED]  |
+-----------------------+      +-----------------------+      +-----------------------+
```

---

## 4.0 Firmware Modules & Repository Layout

| Path | Responsibility |
| :--- | :--- |
| `app.c` / `app.h` | Entry point (`app_init`) creating the FreeRTOS `cold_chain` thread and polling `application_manager_run()`. |
| `Application/` | Core 8-state FSM (`application_manager.c/.h`), telemetry JSON formatting, and alert threshold checks. |
| `Network/` | `wifi_manager.c/.h` (NWP Wi-Fi client lifecycle) and `mqtt_manager.c/.h` (TLS 1.2 MQTT client, command callback, diagnostics). |
| `Sensor/` | `temperature_manager.c/.h` and `humidity_manager.c/.h` interfacing with the onboard Si70xx I2C sensor. |
| `Storage/` | `checkpoint_manager.c/.h` managing NVM3 read/write/clear operations for `checkpoint_data_t`. |
| `Power/` | `power_manager.c/.h`, `sleep_config.c/.h`, and Si91x power manager sources handling PS2/DST sleep and wake hooks. |
| `config/` | Simplicity Studio component headers (`sl_si91x_mqtt_config.h`, `FreeRTOSConfig.h`, `nvm3_config.h`, `pin_config.h`, etc.). |
| `autogen/` | Auto-generated Simplicity SDK initialization, linker script (`linkerfile_SoC.ld`), and SBOM manifests. |
| `firmware/` | Pre-built release images (`.bin`, `.hex`, `.out`, `.rps`, `.s37`, `_isp.bin`) tracked in Git. |
| `LICENSE` | Apache License 2.0. |
| `.gitignore` | Excludes `GNU ARM*/` build trees, intermediate objects (`*.o`, `*.d`, `*.axf`), and archives while keeping `firmware/`. |

---

## 5.0 State Machine Lifecycle

```text
  APP_BOOT
     │
     ▼
  APP_CHECK_ENERGY ──► (Placeholder 3.3 V; future ADC channel_1 read)
     │
     ▼
  APP_CONNECT_WIFI ──► Connect 2.4 GHz Wi-Fi; retry/init NVM3 & load checkpoint
     │
     ▼
  APP_READ_TEMPERATURE ──► Update Si70xx temp & humidity; check 0.0–8.0 °C band
     │
     ▼
  APP_SEND_MQTT ──► Connect TLS 1.2 MQTT (up to 5 retries); gate if V < 2.8 V
     │
     ▼
  APP_WAIT_MQTT_PUBLISH ──► Verify publish, print [MQTT_DIAG], disconnect MQTT
     │
     ▼
  APP_SAVE_CHECKPOINT ──► Increment cycle_count, save NVM3, disconnect Wi-Fi
     │
     ▼
  APP_SLEEP ──► Enter 30 s Deep Sleep Timer (DST) cycle
```

---

## 6.0 Configuration & Telemetry Format

MQTT and node parameters are configured in `config/sl_si91x_mqtt_config.h`:

* **Broker:** HiveMQ Cloud (`MQTT_BROKER_PORT = 8883`, `MQTT_TLS_ENABLE = 1`, `MQTT_SNI_ENABLE = 1`, `MQTT_SEND_CREDENTIALS = 1`)
* **Node / Client ID:** `MQTT_NODE_ID = 1`, `MQTT_CLIENT_ID = "coldchain_si917_01"`
* **Topics:**
  * Telemetry publish: `coldchain/device01/temperature`
  * Command subscribe: `coldchain/device01/command`
  * Status / LWT: `coldchain/device01/status` (`"offline"`)
* **Payload Format:**
  ```json
  {"temperature": 4.25, "humidity": 52.3}
  ```

---

## 7.0 Build & Flashing
1. Open the project in **Silicon Labs Simplicity Studio** (`ps2 before entry_2.slcp`) using **Simplicity SDK 2025.6.3**, **WiseConnect3 SDK 3.5.2**, and **GNU ARM v12.2.1**.
2. Build the project to generate outputs under `GNU ARM v12.2.1 - Default/` (ignored by Git).
3. Pre-built release binaries (`.bin`, `.hex`, `.rps`, `.s37`, `_isp.bin`) are available directly under `firmware/` for flashing to the **BRD2605A / SiWG917** target.
