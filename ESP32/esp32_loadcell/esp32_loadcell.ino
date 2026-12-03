#include <HX711.h>

constexpr int HX711_DATA_PIN  = 25;
constexpr int HX711_CLOCK_PIN = 26;
constexpr int TARE_SAMPLES = 10;

HX711 scale;
long offset = 0;
bool hasTared = false;

bool tarePad() {
    long sum = 0;

    for (int i = 0; i < TARE_SAMPLES; ++i) {
        if (!scale.wait_ready_timeout(1000)) {
            Serial.println("Tare failed: HX711 timed out.");
            return false;
        }

        long raw = scale.read();
        if (raw == -8388608L || raw == 8388607L) {
            Serial.println("Tare failed: ADC at its limit. Check bridge wiring.");
            return false;
        }
        sum += raw;
    }

    offset = sum / TARE_SAMPLES;
    Serial.printf("Tare complete. Offset = %ld\n", offset);
    return true;
}

void setup() {
    Serial.begin(115200);
    scale.begin(HX711_DATA_PIN, HX711_CLOCK_PIN);
    Serial.println("Leave the pad empty. Send t to tare.");
}

void loop() {
    if (Serial.available()) {
        char command = Serial.read();
        if (command == 't' || command == 'T') {
            hasTared = tarePad();
        }
    }

    if (!scale.wait_ready_timeout(1000)) {
        Serial.println("HX711 timeout. Check 3V3, GND, DT and SCK.");
        return;
    }

    long raw = scale.read();
    Serial.printf("RAW = %ld", raw);

    if (hasTared) {
        Serial.printf(" | TARED = %ld", raw - offset);
    }
    Serial.println();
    delay(150);
}