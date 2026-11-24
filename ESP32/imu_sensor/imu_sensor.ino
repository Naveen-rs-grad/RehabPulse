#include <Arduino.h>
#include <Wire.h>
#include <math.h>

constexpr uint8_t IMU_ADDR = 0x68;

float zeroOffset = 0.0f;
float filteredAngle = 0.0f;
bool calibrated = false;
bool ready = false;

bool writeRegister(TwoWire &bus, uint8_t reg, uint8_t value) {
  bus.beginTransmission(IMU_ADDR);
  bus.write(reg);
  bus.write(value);
  return bus.endTransmission() == 0;
}

bool initIMU(TwoWire &bus) {
  if (!writeRegister(bus, 0x6B, 0x00)) return false;  // Wake sensor
  delay(100);
  return writeRegister(bus, 0x1C, 0x00);               // ±2 g
}

bool readTilt(TwoWire &bus, float &angle) {
  bus.beginTransmission(IMU_ADDR);
  bus.write(0x3B);  // Start of accelerometer data
  if (bus.endTransmission(false) != 0) return false;

  uint8_t data[6];
  if (bus.requestFrom(IMU_ADDR, sizeof(data)) != sizeof(data)) return false;

  for (size_t i = 0; i < sizeof(data); ++i) {
    data[i] = bus.read();
  }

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

  bool thighOK = Wire.begin(21, 22, 100000) && initIMU(Wire);
  bool shinOK = Wire1.begin(32, 33, 100000) && initIMU(Wire1);

  Serial.printf("Thigh: %s | Shin: %s\n",
                thighOK ? "ready" : "init failed",
                shinOK ? "ready" : "init failed");

  ready = thighOK && shinOK;
  if (ready) Serial.println("Hold sensors aligned and send z to zero.");
}

void loop() {
  delay(100);
  if (!ready) return;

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

  Serial.printf("Thigh: %.1f | Shin: %.1f", thighAngle, shinAngle);
  if (calibrated) {
    float kneeAngle = fabsf(normalizeAngle(relativeAngle - zeroOffset));
    filteredAngle = 0.8f * filteredAngle + 0.2f * kneeAngle;
    Serial.printf(" | Knee Angle: %.1f deg\n", filteredAngle);
  } else {
    Serial.println(" | Send z to calibrate");
  }
}