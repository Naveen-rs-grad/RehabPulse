#include <Arduino.h>
#include <HX711.h>

constexpr int DATA_PIN = 25;
constexpr int CLOCK_PIN = 26;

constexpr long PLACE_COUNTS  = 3000;
constexpr long REMOVE_COUNTS = 1500;
constexpr int CONFIRM_SAMPLES = 3;

HX711 scale;

float emptyBaseline;
float cycleBaseline;
float meanResponse;
unsigned long loadedSamples;
unsigned long cycleNumber = 0;

bool loaded = false;
int consecutive = 0;
long history[3];
int nextSlot = 0;

long medianOfThree(long a, long b, long c) {
    if (a > b) { long tmp = a; a = b; b = tmp; }
    if (b > c) { long tmp = b; b = c; c = tmp; }
    return max(a, b);
}

void setup() {
    Serial.begin(115200);
    scale.begin(DATA_PIN, CLOCK_PIN);
    Serial.println("Starting. Leave the pad empty.");

    long sum = 0;
    int samples = 0;
    while (samples < 25) {
        if (!scale.wait_ready_timeout(1000)) {
            Serial.println("Waiting for HX711. Check power, DT and SCK.");
            samples = 0;
            sum = 0;
            continue;
        }
        sum += scale.read();
        ++samples;
    }

    emptyBaseline = sum / 25.0f;
    for (int i = 0; i < 3; ++i) {
        history[i] = lroundf(emptyBaseline);
    }
    Serial.printf("READY | empty baseline = %.0f counts\n", emptyBaseline);
}

void loop() {
    if (!scale.wait_ready_timeout(1000)) {
        consecutive = 0;
        Serial.println("HX711 timeout");
        return;
    }

    history[nextSlot] = scale.read();
    nextSlot = (nextSlot + 1) % 3;
    long raw = medianOfThree(history[0], history[1], history[2]);

    if (!loaded) {
        float delta = raw - emptyBaseline;
        consecutive = (delta >= PLACE_COUNTS) ? consecutive + 1 : 0;

        if (consecutive >= CONFIRM_SAMPLES) {
            loaded = true;
            consecutive = 0;
            ++cycleNumber;
            cycleBaseline = emptyBaseline;  // Freeze zero while loaded
            meanResponse = 0;
            loadedSamples = 0;
            Serial.printf("Cycle %lu | WEIGHT PLACED\n", cycleNumber);
        } else if (fabsf(delta) < REMOVE_COUNTS) {
            emptyBaseline += 0.02f * delta;  // Follow slow empty-pad drift
        }
        return;
    }

    float delta = raw - cycleBaseline;
    consecutive = (delta <= REMOVE_COUNTS) ? consecutive + 1 : 0;

    if (consecutive >= CONFIRM_SAMPLES) {
        Serial.printf("Cycle %lu | WEIGHT REMOVED", cycleNumber);
        if (loadedSamples > 0) {
            Serial.printf(" | mean load change = %+.0f counts", meanResponse);
        }
        Serial.println();
        loaded = false;
        consecutive = 0;
    } else if (delta >= PLACE_COUNTS) {
        ++loadedSamples;
        meanResponse += (delta - meanResponse) / loadedSamples;
    }
}