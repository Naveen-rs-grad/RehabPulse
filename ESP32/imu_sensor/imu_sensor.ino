#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_system.h>
#include <rehab_network.h>
#include <rehab_knee.h>

constexpr uint8_t IMU_ADDR=0x68;
constexpr int THIGH_SDA=21,THIGH_SCL=22,SHIN_SDA=32,SHIN_SCL=33;
constexpr uint32_t I2C_CLOCK=100000; //100 kHz.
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

bool readRegister(TwoWire &bus, uint8_t address, uint8_t reg, uint8_t &value) {
  bus.beginTransmission(address);
  bus.write(reg);
  if (bus.endTransmission(false) != 0) return false;
  if (bus.requestFrom(address, size_t(1)) != 1) return false;
  value = bus.read();//For the address mentioned it gets the value
  return true;
}

bool initIMU(TwoWire &bus, const char *name) {
  uint8_t identity = 0;
  if (!readRegister(bus, IMU_ADDR, 0x75, identity)) {
    Serial.printf("IMU %s: cannot read WHO_AM_I at 0x%02X\n", name, IMU_ADDR);
    if (readRegister(bus, 0x69, 0x75, identity)) {
      Serial.printf("IMU %s: device at 0x69, WHO_AM_I=0x%02X; connect AD0 to GND for 0x68\n",
                    name, identity);
    }
    return false;
  }
  Serial.printf("IMU %s: address=0x%02X WHO_AM_I=0x%02X\n", name, IMU_ADDR, identity);
  if (identity != 0x68) {
    Serial.printf("IMU %s: expected MPU6050 identity 0x68; check module and SDA/SCL wiring\n", name);
    return false;
  }
  //0x6B is the power management register
  if (!writeRegister(bus, 0x6B, 0x00)) {  // Wake sensor, On this bus, write the value 0x00 into the sensor’s register 0x6B
    Serial.printf("IMU %s: wake register write failed\n", name);
    return false;
  }
  delay(100);
  if (!writeRegister(bus, 0x1C, 0x00)) {  // Select +/-2 g
    Serial.printf("IMU %s: accelerometer range write failed\n", name);
    return false;
  }
  return true;
}

bool readTilt(TwoWire &bus, float &angle) {
  bus.beginTransmission(IMU_ADDR);
  bus.write(0x3B);  // First accelerometer register
  if (bus.endTransmission(false) != 0) return false;

  uint8_t data[6];
  if (bus.requestFrom(IMU_ADDR, sizeof(data)) != sizeof(data)) { //asks the sensor for six consecutive bytes, starting at the register selected earlier.
    return false;
  }

  for (size_t i = 0; i < sizeof(data); ++i) {
    data[i] = bus.read();
  }

  //0,1 -> acceleration X, 2,3 -> acceleration Y, 4,5 -> acceleration Z
  // The MPU6050 sends each signed axis value high byte first.
  int16_t ax = (int16_t)((data[0] << 8) | data[1]);
  int16_t az = (int16_t)((data[4] << 8) | data[5]);

  angle = atan2f(-(float)ax, (float)az) * 180.0f / PI; //* 180.0f / PI - converts radians into degrees.
  return true;
}

float normalizeAngle(float angle) {
  while (angle > 180.0f) angle -= 360.0f;
  while (angle < -180.0f) angle += 360.0f;
  return angle;
}


void sendPacket(const RpPacket &packet) {
    if (!udpReady || WiFi.status()!=WL_CONNECTED) return; //Checks the connect before sending
    char frame[RP_CAP];
    if (rp_format(&packet,frame) && udp.beginPacket(WiFi.gatewayIP(),RP_UDP_PORT)) {
        udp.write(reinterpret_cast<const uint8_t *>(frame),strlen(frame)); udp.endPacket();
    } //Packet -> text message , send using UDP
}
bool initSensor(TwoWire &bus, const char *name, int sda, int scl) {
    if (!bus.begin(sda,scl,I2C_CLOCK)) { //wire.begin which configuers the I2C
        Serial.printf("IMU %s: I2C bus start failed (SDA=%d SCL=%d)\n",name,sda,scl);
        return false;
    }
    bus.setTimeOut(50);
    bool ready=initIMU(bus,name);
    if (ready) {
        float tilt;
        ready=readTilt(bus,tilt);
        if (ready) Serial.printf("IMU %s: first tilt=%.2f deg\n",name,tilt);
        else Serial.printf("IMU %s: accelerometer read failed\n",name);
    }
    if (!ready) {
        Serial.printf("IMU %s: idle SDA=%d SCL=%d (normally both 1)\n",
                      name,digitalRead(sda),digitalRead(scl));
    }
    return ready;
}
bool initSensors() {
  //Each wire handles a separate bus for I2C comm
    bool thigh=initSensor(Wire,"thigh",THIGH_SDA,THIGH_SCL); //both users have same I2C address, uses wire(thigh) & wire1(shin) having separate I2C bus - wires are from wire library
    bool shin=initSensor(Wire1,"shin",SHIN_SDA,SHIN_SCL);
    Serial.printf("IMU thigh=%s shin=%s\n",thigh ? "OK" : "ERROR",shin ? "OK" : "ERROR");
    return thigh && shin;
}
void setup() {
    Serial.begin(115200); //Prints for debug purpose - view in serial prints
    Serial.printf("KNEE IMU diagnostics v2 | thigh SDA=%d SCL=%d | shin SDA=%d SCL=%d\n",
        THIGH_SDA,THIGH_SCL,SHIN_SDA,SHIN_SCL);
    static rehab::Knee engine(esp_random()); node=&engine; node->reply=sendPacket; //SW object to measure knee measurments
    WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(true); WiFi.begin(RP_SSID,RP_PASSWORD); //STA - Station, setting the node to act as station(joins an exisiting wifi nw), Auto reconnect enabled to reconnect if wifi is dropped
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
            !strcmp(p.node,RP_KNEE)) node->command(p,now); //Commands has PING, READ & ZERO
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
