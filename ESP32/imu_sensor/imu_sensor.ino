#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <math.h>

// Both sensors use 0x68 on separate I2C buses.
constexpr uint8_t IMU_ADDR = 0x68;
constexpr int THIGH_SDA = 21;
constexpr int THIGH_SCL = 22;
constexpr int SHIN_SDA = 32;
constexpr int SHIN_SCL = 33;
constexpr uint32_t I2C_CLOCK = 100000;

// Must match the receiver sketch.
const char *SSID = "RehabPulse-Test";
const char *PASSWORD = "RehabPulse123";
constexpr uint16_t UDP_PORT = 4210;

WiFiUDP udp;
uint32_t sampleNumber = 0;
bool wifiWasConnected = false;
bool sensorsReady = false;
bool calibrated = false;
float zeroOffset = 0.0f;
float filteredAngle = 0.0f;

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

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("RehabPulse - Wireless Sensor Node");

  bool thighOK = Wire.begin(THIGH_SDA, THIGH_SCL, I2C_CLOCK)
                 && initIMU(Wire);
  bool shinOK = Wire1.begin(SHIN_SDA, SHIN_SCL, I2C_CLOCK)
                && initIMU(Wire1);

  Serial.printf("Thigh: %s | Shin: %s\n",
                thighOK ? "ready" : "init failed",
                shinOK ? "ready" : "init failed");

  sensorsReady = thighOK && shinOK;
  if (!sensorsReady) return;

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(SSID, PASSWORD);

  Serial.println("Connecting to RehabPulse receiver...");
  Serial.println("Hold sensors aligned and send lowercase z to zero.");
}

void loop() {
  delay(100);
  if (!sensorsReady) return;

  bool wifiConnected = (WiFi.status() == WL_CONNECTED);
  if (wifiConnected != wifiWasConnected) {
    if (wifiConnected) {
      Serial.print("Wi-Fi connected. Receiver IP: ");
      Serial.println(WiFi.gatewayIP());
    } else {
      Serial.println("Wi-Fi disconnected");
    }
    wifiWasConnected = wifiConnected;
  }

  float thighAngle, shinAngle;
  if (!readTilt(Wire, thighAngle)) {
    Serial.println("Thigh read failed");
    return;
  }
  if (!readTilt(Wire1, shinAngle)) {
    Serial.println("Shin read failed");
    return;
  }

  float relativeAngle = normalizeAngle(shinAngle - thighAngle);

  while (Serial.available()) {
    if (Serial.read() == 'z') {
      zeroOffset = relativeAngle;
      filteredAngle = 0.0f;
      calibrated = true;
      Serial.println("Zero calibration completed");
    }
  }

  ++sampleNumber;
  char message[128];

  if (calibrated) {
    float kneeAngle = fabsf(normalizeAngle(relativeAngle - zeroOffset));
    filteredAngle = 0.8f * filteredAngle + 0.2f * kneeAngle;

    snprintf(message, sizeof(message),
             "#%lu | Thigh: %.1f | Shin: %.1f | Knee: %.1f deg",
             (unsigned long)sampleNumber, thighAngle, shinAngle, filteredAngle);
  } else {
    snprintf(message, sizeof(message),
             "#%lu | Thigh: %.1f | Shin: %.1f | Waiting for z calibration",
             (unsigned long)sampleNumber, thighAngle, shinAngle);
  }

  // Print locally and send the same line to the receiver.
  Serial.println(message);
  if (wifiConnected && udp.beginPacket(WiFi.gatewayIP(), UDP_PORT)) {
    udp.print(message);
    udp.endPacket();
  }
}