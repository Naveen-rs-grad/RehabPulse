#include <Arduino.h>
#include <HX711.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_system.h>
#include <rehab_network.h>
#include <rehab_loadcell.h>

// Imported exactly from the user's calibrated Arduino/test/test.ino.
// Reference is 5000 GRAMS, signed response is -1864 ADC counts.
// grams = (raw - emptyOffset) * 5000 / -1864
constexpr double REFERENCE_GRAMS = 5000.0;
constexpr long REFERENCE_DELTA_COUNTS = -1864L;
constexpr double CALIBRATION_COUNTS_PER_GRAM = REFERENCE_DELTA_COUNTS / REFERENCE_GRAMS;
// The test sketch measured zero at runtime; it supplied no fixed empty offset.
// One explicit empty-pad TARE records it. Factor AND zero survive reboot.
constexpr uint32_t CALIBRATION_PROFILE = 3;

constexpr int DATA_PIN = 25;
constexpr int CLOCK_PIN = 26;
HX711 scale;
Preferences preferences;
WiFiUDP udp;
rehab::LoadCell *node;
bool storageReady=false,udpReady=false,wasConnected=false;
uint32_t lastConnect=0,bootAt=0;

bool saveCalibration(const rehab::Calibration &calibration) {
    return storageReady &&
        preferences.putBytes("cal-v1",&calibration,sizeof(calibration))==sizeof(calibration) &&
        preferences.putUInt("profile",CALIBRATION_PROFILE)==sizeof(uint32_t);
}
void sendPacket(const RpPacket &packet) {
    if (!udpReady || WiFi.status()!=WL_CONNECTED) return;
    char frame[RP_CAP];
    if (rp_format(&packet,frame) && udp.beginPacket(WiFi.gatewayIP(),RP_UDP_PORT)) {
        udp.write(reinterpret_cast<const uint8_t *>(frame),strlen(frame)); udp.endPacket();
    }
}
void setup() {
    Serial.begin(115200);
    scale.begin(DATA_PIN,CLOCK_PIN,128);
    static rehab::LoadCell engine(esp_random());
    node=&engine; node->save=saveCalibration; node->reply=sendPacket;
    node->configureFactor(CALIBRATION_COUNTS_PER_GRAM);
    storageReady=preferences.begin("loadcell",false);
    rehab::Calibration saved={};
    if (storageReady && preferences.getUInt("profile",0)==CALIBRATION_PROFILE &&
        preferences.getBytesLength("cal-v1")==sizeof(saved) &&
        preferences.getBytes("cal-v1",&saved,sizeof(saved))==sizeof(saved) &&
        rehab::validCalibration(saved) &&
        fabs(saved.factor-CALIBRATION_COUNTS_PER_GRAM)<1e-9) node->restore(saved);
    Serial.printf("LOAD boot=%lu factor=%.9f counts/g zero=%s\n",
        (unsigned long)node->boot,node->factor,node->tared ? "RESTORED" : "TARE_REQUIRED");
    WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(true); WiFi.begin(RP_SSID,RP_PASSWORD);
    Serial.printf("MAC=%s DOUT=25 SCK=26\n",WiFi.macAddress().c_str());
    bootAt=millis();
}
void loop() {
    uint32_t now=millis();
    bool connected=WiFi.status()==WL_CONNECTED;
    if (connected && !wasConnected) {
        udpReady=udp.begin(RP_UDP_PORT);
        Serial.printf("WIFI=%s BRIDGE=%s\n",WiFi.localIP().toString().c_str(),WiFi.gatewayIP().toString().c_str());
    } else if (!connected && wasConnected) { udp.stop(); udpReady=false; }
    wasConnected=connected;
    if (!connected && now-lastConnect>=5000) { lastConnect=now; WiFi.reconnect(); }
    if (udpReady) for (unsigned i=0;i<4;++i) {
        int length=udp.parsePacket();
        if (length<=0) break;
        if (length>=RP_CAP || udp.remoteIP()!=WiFi.gatewayIP() || udp.remotePort()!=RP_UDP_PORT) {
            udp.clear(); continue;
        }
        char frame[RP_CAP]; int n=udp.read(frame,sizeof(frame));
        RpPacket command;
        if (n==length && rp_parse(frame,(size_t)n,&command) && command.type=='C' &&
            !strcmp(command.node,RP_NODE)) node->command(command,now);
    }
    if (scale.is_ready()) {
        int32_t raw=(int32_t)scale.read();
        if (now-bootAt>=2000) node->onRaw(raw,now);
    }
    if (now-bootAt>=2000) node->poll(now);
    delay(1);
}
