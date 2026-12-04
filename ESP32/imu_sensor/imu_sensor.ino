#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_system.h>
#include <rehab_network.h>
#include <rehab_knee.h>

// Existing IMU pins, address, range and tilt convention are preserved.
constexpr uint8_t IMU_ADDR=0x68;
constexpr int THIGH_SDA=21,THIGH_SCL=22,SHIN_SDA=32,SHIN_SCL=33;
constexpr uint32_t I2C_CLOCK=100000;
WiFiUDP udp;
rehab::Knee *node;
bool sensorsReady=false,udpReady=false,wasConnected=false;
uint32_t lastSample=0,lastConnect=0,lastInit=0;
bool writeRegister(TwoWire &bus, uint8_t reg, uint8_t value) {
  bus.beginTransmission(IMU_ADDR);
  bus.write(reg);
  bus.write(value);
  return bus.endTransmission() == 0;
}

bool initIMU(TwoWire &bus) {
  if (!writeRegister(bus, 0x6B, 0x00)) return false;  // Wake sensor
  delay(100);
  return writeRegister(bus, 0x1C, 0x00);              // Select ±2 g
}

bool readTilt(TwoWire &bus, float &angle) {
  bus.beginTransmission(IMU_ADDR);
  bus.write(0x3B);  // First accelerometer register
  if (bus.endTransmission(false) != 0) return false;

  uint8_t data[6];
  if (bus.requestFrom(IMU_ADDR, sizeof(data)) != sizeof(data)) {
    return false;
  }

  for (size_t i = 0; i < sizeof(data); ++i) {
    data[i] = bus.read();
  }

  // The MPU6050 sends each signed axis value high byte first.
  int16_t ax = (int16_t)((data[0] << 8) | data[1]);
  int16_t az = (int16_t)((data[4] << 8) | data[5]);

  angle = atan2f(-(float)ax, (float)az) * 180.0f / PI;
  return true;
}

float normalizeAngle(float angle) {
  while (angle > 180.0f) angle -= 360.0f;
  while (angle < -180.0f) angle += 360.0f;
  return angle;
}


void sendPacket(const RpPacket &packet) {
    if (!udpReady || WiFi.status()!=WL_CONNECTED) return;
    char frame[RP_CAP];
    if (rp_format(&packet,frame) && udp.beginPacket(WiFi.gatewayIP(),RP_UDP_PORT)) {
        udp.write(reinterpret_cast<const uint8_t *>(frame),strlen(frame)); udp.endPacket();
    }
}
bool initSensors() {
    bool thigh=Wire.begin(THIGH_SDA,THIGH_SCL,I2C_CLOCK) && initIMU(Wire);
    bool shin=Wire1.begin(SHIN_SDA,SHIN_SCL,I2C_CLOCK) && initIMU(Wire1);
    Serial.printf("IMU thigh=%s shin=%s\n",thigh ? "OK" : "ERROR",shin ? "OK" : "ERROR");
    return thigh && shin;
}
void setup() {
    Serial.begin(115200);
    static rehab::Knee engine(esp_random()); node=&engine; node->reply=sendPacket;
    WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(true); WiFi.begin(RP_SSID,RP_PASSWORD);
    sensorsReady=initSensors();
    Serial.printf("KNEE MAC=%s boot=%lu | request READ KNEE / ZERO KNEE through STM32\n",
        WiFi.macAddress().c_str(),(unsigned long)node->boot);
    lastInit=millis();
}
void loop() {
    uint32_t now=millis();
    bool connected=WiFi.status()==WL_CONNECTED;
    if (connected && !wasConnected) udpReady=udp.begin(RP_UDP_PORT);
    else if (!connected && wasConnected) { udp.stop(); udpReady=false; }
    wasConnected=connected;
    if (!connected && now-lastConnect>=5000) { lastConnect=now; WiFi.reconnect(); }
    if (udpReady) for (unsigned i=0;i<4;++i) {
        int length=udp.parsePacket(); if (length<=0) break;
        if (length>=RP_CAP || udp.remoteIP()!=WiFi.gatewayIP() || udp.remotePort()!=RP_UDP_PORT) {
            udp.clear(); continue;
        }
        char frame[RP_CAP]; int n=udp.read(frame,sizeof(frame)); RpPacket p;
        if (n==length && rp_parse(frame,(size_t)n,&p) && p.type=='C' &&
            !strcmp(p.node,RP_KNEE)) node->command(p,now);
    }
    if (!sensorsReady && now-lastInit>=5000) {
        lastInit=now; sensorsReady=initSensors();
    }
    if (now-lastSample>=20) {
        lastSample=now;
        float thigh,shin;
        if (sensorsReady && readTilt(Wire,thigh) && readTilt(Wire1,shin))
            node->onAngles(thigh,shin,now);
        else { node->fault(); sensorsReady=false; }
    }
    node->poll(now); delay(1);
}
