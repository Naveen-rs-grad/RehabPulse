#pragma once
// Existing knee network is retained. Both ESP32 sketches use these settings.
// No peer MAC configuration is needed for the existing AP + UDP transport.
constexpr const char *RP_SSID = "RehabPulse-Test";
constexpr const char *RP_PASSWORD = "RehabPulse123";
constexpr uint16_t RP_UDP_PORT = 4210;
constexpr int RP_WIFI_CHANNEL = 1;
constexpr int RP_BRIDGE_RX = 16;
constexpr int RP_BRIDGE_TX = 17;
constexpr uint32_t RP_UART_BAUD = 115200;
