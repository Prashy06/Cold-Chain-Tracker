# Cold Chain Tracker — Edge Telemetry & Power-Aware Monitoring Node

**Document Version:** 0.5 (Alpha)  
**Target Hardware:** Silicon Labs SiWG917 Wireless MCU (BRD2605A)  
**Core Framework:** Simplicity SDK 2025.6.3 / WiseConnect3 SDK 3.5.2 / FreeRTOS  

---

## 1.0 Overview
This repository contains the firmware framework for a power-aware Cold Chain Tracker node built on the Silicon Labs SiWG917 wireless SoC. The system is designed to periodically wake from deep sleep, sample environmental telemetry (temperature and humidity via the onboard Si70xx I2C sensor), publish encrypted JSON payloads over MQTT/TLS 1.2 to a cloud broker (HiveMQ Cloud), persist cycle state to NVM3 flash memory, and return to low-power sleep.

### 1.1 Implementation Status
* **[COMPLETED] Core State Machine & FreeRTOS Task:** Deterministic `application_manager` state machine (`APP_BOOT` -> `APP_CHECK_ENERGY` -> `APP_CONNECT_WIFI` -> `APP_READ_TEMPERATURE` -> `APP_SEND_MQTT` -> `APP_WAIT_MQTT_PUBLISH` -> `APP_SAVE_CHECKPOINT` -> `APP_SLEEP`) running on CMSIS-OS2 / FreeRTOS.
* **[COMPLETED] Environmental Sensing:** Temperature and humidity acquisition via `temperature_manager` and `humidity_manager` using the Si70xx sensor over I2C2, with configurable high/low temperature alert thresholds (`0.0 C` to `8.0 C`).
* **[COMPLETED] Wi-Fi & TLS 1.2 MQTT Telemetry:** Network connectivity via `wifi_manager` and encrypted MQTT publishing/command subscription via `mqtt_manager` (port 8883, SNI enabled, HiveMQ Cloud).
* **[COMPLETED] NVM3 Checkpointing & Power Management:** Persistent cycle/state storage via `checkpoint_manager` and deep-sleep (DST) cycle management via `power_manager` and `sleep_config`.
* **[IN PROGRESS / PLANNED] ADC Energy Monitoring:** Replacing the placeholder `3.3 V` reading in `APP_CHECK_ENERGY` with live ADC channel 1 voltage sampling for brownout-aware transmission gating (`POWER_LOW_THRESHOLD_V = 2.8 V`).
* **[IN PROGRESS / PLANNED] Mesh Command Dispatch:** Expanding `on_mqtt_command` to parse and execute downstream control commands beyond recording `last_command_code`.

---

## 2.0 Key Features
* **Power-Aware Duty Cycling:** Coordinates Wi-Fi bring-up, sensor polling, TLS MQTT transmission, and Wi-Fi teardown around deep-sleep cycles to minimize energy consumption.
* **Persistent State Checkpointing:** Stores node ID, cycle count, last FSM state, last temperature, and wakeup flags in NVM3 across sleep/wake transitions.
* **Secure Cloud Telemetry:** Publishes structured JSON payloads (`{"temperature": ..., "humidity": ...}`) over TLS 1.2 with SNI and credential authentication.
* **Modular Architecture:** Separates responsibilities cleanly across `Application/`, `Network/`, `Sensor/`, `Power/`, and `Storage/` modules.

---

## 3.0 System Architecture & Pipeline

The firmware execution lifecycle is organized as a sequential state-machine pipeline:

```text
+-----------------------+      +-----------------------+      +-----------------------+
|   1. Wake & Sensing   | ---> |  2. Wi-Fi & MQTT/TLS  | ---> | 3. NVM3 & Deep Sleep  |
| (Si70xx Temp/Humid)   |      |  [FULLY IMPLEMENTED]  |      |  [FULLY IMPLEMENTED]  |
+-----------------------+      +-----------------------+      +-----------------------+
```
