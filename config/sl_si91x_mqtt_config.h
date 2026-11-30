/***************************************************************************//**
 * @file  sl_si91x_mqtt_config.h
 * @brief Cold Chain Tracker MQTT configuration.
 *
 * HiveMQ Cloud broker – TLS 1.2, port 8883, SNI enabled.
 * Device publishes on port 8883 (TLS 1.2, SNI required).
 ******************************************************************************/

#ifndef SL_SI91X_MQTT_CONFIG_H
#define SL_SI91X_MQTT_CONFIG_H

/* Node identity used for topics and checkpoint. */
#define MQTT_NODE_ID 1

/* HiveMQ Cloud broker – TLS 1.2, port 8883, SNI required. */
#define MQTT_BROKER_HOST "1af55bbf7c404fc9be608dd61df68466.s1.eu.hivemq.cloud"/* TLS 1.2 MQTT port – SNI enabled, credentials enabled below. */
#define MQTT_BROKER_PORT 8883

/* Local client source port used by the NWP. */
#define MQTT_CLIENT_PORT 1

/* Client identifier sent in the CONNECT packet. */
#define MQTT_CLIENT_ID "coldchain_si917_01"

/* HiveMQ Cloud requires TLS authentication. */
#define MQTT_SEND_CREDENTIALS 1
#define MQTT_USERNAME "cold_tracker"
#define MQTT_PASSWORD "12345678"

/* TLS and SNI enabled for HiveMQ Cloud connection. */
#define MQTT_TLS_ENABLE 1
#define MQTT_SNI_ENABLE 1

/* MQTT topics. */
#define MQTT_TELEMETRY_TOPIC "coldchain/device01/temperature"
#define MQTT_COMMAND_TOPIC   "coldchain/device01/command"
#define MQTT_STATUS_TOPIC    "coldchain/device01/status"
#define MQTT_WILL_MESSAGE    "offline"

/* Connection parameters. */
#define MQTT_CONNECT_TIMEOUT_MS      15000
#define MQTT_KEEP_ALIVE_INTERVAL_SEC 60
#define MQTT_KEEP_ALIVE_RETRIES      0

#endif /* SL_SI91X_MQTT_CONFIG_H */
