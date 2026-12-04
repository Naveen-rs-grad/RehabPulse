#include <Arduino.h>
#include <HX711.h>

constexpr int HX711_DT  = 25;
constexpr int HX711_SCK = 26;

// Your previous test object produced roughly 6,000–8,500 counts.
constexpr long LOAD_ON_COUNTS  = 3000;
constexpr long LOAD_OFF_COUNTS = 1500;
constexpr int CONFIRM_SAMPLES = 3;

HX711 scale;
long zeroOffset = 0;
bool zeroValid = false;
bool loaded = false;
int consecutive = 0;
uint32_t lastPrint = 0;

bool readSample(long &raw) {
    if (!scale.wait_ready_timeout(1000)) {
        Serial.println("TIMEOUT | Check HX711 power, GND, DT and SCK.");
        return false;
    }

    raw = scale.read();
    if (raw == -8388608L || raw == 8388607L) {
        Serial.printf("ADC LIMIT | raw=%ld | Check bridge wiring.\n", raw);
        return false;
    }
    return true;
}

void tareEmptyPad() {
    Serial.println("Taring... keep the pad empty and still.");
    zeroValid = false;
    loaded = false;
    consecutive = 0;

    long sum = 0;
    long raw;
    for (int i = 0; i < 16; ++i) {
        if (!readSample(raw)) {
            Serial.println("Tare failed. Send t to retry.");
            return;
        }
        sum += raw;
    }

    zeroOffset = sum / 16;
    zeroValid = true;
    Serial.printf("READY | empty baseline=%ld\n", zeroOffset);
}

void setup() {
    Serial.begin(115200);
    scale.begin(HX711_DT, HX711_SCK);
    Serial.println("HX711 test | Leave pad empty. Send t to set zero.");
}

void loop() {
    if (Serial.available()) {
        char cmd = Serial.read();
        if (cmd == 't' || cmd == 'T') {
            tareEmptyPad();
            return;
        }
    }

    long raw;
    if (!readSample(raw)) {
        consecutive = 0;
        return;
    }

    long delta = raw - zeroOffset;
    if (zeroValid) {
        long magnitude = labs(delta);
        bool crossing = loaded ? magnitude <= LOAD_OFF_COUNTS
                               : magnitude >= LOAD_ON_COUNTS;

        consecutive = crossing ? consecutive + 1 : 0;
        if (consecutive >= CONFIRM_SAMPLES) {
            loaded = !loaded;
            consecutive = 0;
            Serial.printf("%s | delta=%+ld counts\n",
                          loaded ? "LOAD DETECTED" : "LOAD REMOVED", delta);
        }
    }

    if (millis() - lastPrint >= 250) {
        lastPrint = millis();
        if (zeroValid) {
            Serial.printf("raw=%ld | delta=%+ld | %s\n",
                          raw, delta, loaded ? "LOADED" : "EMPTY");
        } else {
            Serial.printf("raw=%ld | Send t with pad empty\n", raw);
        }
    }
}