#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>

const char *SSID = "RehabPulse-Test";
const char *PASSWORD = "RehabPulse123";
constexpr uint16_t UDP_PORT = 4210;

WiFiUDP udp;

void setup() {
  Serial.begin(115200);
  delay(1000);

  WiFi.mode(WIFI_AP);

  if (!WiFi.softAP(SSID, PASSWORD)) {
    Serial.println("Could not start receiver Wi-Fi");
    return;
  }

  if (!udp.begin(UDP_PORT)) {
    Serial.println("Could not open UDP port");
    return;
  }

  Serial.print("Receiver ready at ");
  Serial.println(WiFi.softAPIP());
  Serial.println("Waiting for wearable...");
}

void loop() {
  if (udp.parsePacket() <= 0) {
    delay(1);
    return;
  }

  char message[128];
  int length = udp.read(message, sizeof(message) - 1);

  if (length > 0) {
    message[length] = '\0';
    Serial.println(message);
  }
}