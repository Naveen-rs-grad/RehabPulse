
#include <Arduino.h>
#include "HX711.h"

#define HX_DOUT 19
#define HX_SCK  18

HX711 scale;

float calibrationFactor = 1.0f;
bool calibrated = false;
unsigned long lastReading = 0;

void printHelp() {
  Serial.println("\n=== RehabPulse Weighing Node ===");
  Serial.println("Commands:");
  Serial.println("t     : Tare empty platform");
  Serial.println("c 5   : Calibrate using a 5 kg weight");
  Serial.println("h     : Show commands");
}

void setup() {
  Serial.begin(115200);
  Serial.setTimeout(100);
  delay(1000);

  Serial.println("Initializing HX711...");
  scale.begin(HX_DOUT, HX_SCK);

  if (!scale.wait_ready_timeout(3000)) {
    Serial.println("ERROR: HX711 not responding.");
    return;
  }

  Serial.println("Keep the platform empty...");
  delay(2000);

  scale.set_scale();
  scale.tare(10);

  Serial.println("Tare complete!");
  printHelp();
}

void loop() {

  // Process commands from Serial Monitor
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();

    if (cmd == "t") {
      if (scale.wait_ready_timeout(1000)) {
        scale.tare(10);
        Serial.println("Tare completed.");
      }
    }

    else if (cmd.startsWith("c ")) {
      float knownKg = cmd.substring(2).toFloat();

      if (knownKg > 0 &&
          scale.wait_ready_timeout(1000)) {

        double raw = scale.get_value(15);

        if (fabs(raw) < 1000.0) {
          Serial.println("Calibration signal too small.");
        } else {
          calibrationFactor = raw / knownKg;
          scale.set_scale(calibrationFactor);
          calibrated = true;

          Serial.print("Calibration factor: ");
          Serial.println(calibrationFactor, 3);
          Serial.println("Calibration complete!");
        }
      }
    }

    else if (cmd == "h") {
      printHelp();
    }
  }

  // Print measurements every second
  if (millis() - lastReading >= 1000) {
    lastReading = millis();

    if (!scale.wait_ready_timeout(1000)) {
      Serial.println("ERROR: HX711 not ready.");
      return;
    }

    if (!calibrated) {
      double raw = scale.get_value(5);

      Serial.print("Raw reading: ");
      Serial.println(raw, 0);
    } else {
      float weightKg = scale.get_units(5);
      float forceN = weightKg * 9.80665f;

      Serial.print("Weight: ");
      Serial.print(weightKg, 2);
      Serial.print(" kg | Force: ");
      Serial.print(forceN, 2);
      Serial.println(" N");
    }
  }
}
