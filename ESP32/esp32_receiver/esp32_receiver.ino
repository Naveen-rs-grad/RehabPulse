#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_system.h>
#include <rehab_network.h>
#include <rehab_protocol.h>
#include <rehab_tx.h>

WiFiUDP udp;
HardwareSerial controller(2);
RpLine uartLine={};
RpTx uartTx={};
struct Route { IPAddress ip; uint32_t seen=0; bool known=false; } routes[2];
uint32_t bridgeBoot=0,badRadio=0,badUart=0;
void queueController(const char *frame) { //Stores messages in a waiting queue for tx to STM32
    char line[RP_CAP+1]; size_t n=strlen(frame);
    if (n>=RP_CAP) return;
    memcpy(line,frame,n); line[n++]='\n'; rp_tx_put(&uartTx,line,n); //copies to UART buffer, not send
}
void pollController() {
    for (unsigned i=0;i<512 && controller.available();++i) {
        int ready=rp_line_byte(&uartLine,(unsigned char)controller.read());
        if (ready<0) { ++badUart; continue; }
        if (!ready) continue;
        RpPacket p;
        if (!rp_parse(uartLine.data,strlen(uartLine.data),&p) || p.type!='C') { ++badUart; continue; }
        if (!strcmp(p.node,RP_BRIDGE)) {
            RpPacket answer={}; answer.type='R'; strcpy(answer.node,RP_BRIDGE);
            answer.boot=bridgeBoot; answer.session=p.session; answer.id=p.id;
            strcpy(answer.op,"PING"); strcpy(answer.code,"OK");
            char frame[RP_CAP]; if (rp_format(&answer,frame)) queueController(frame);
            continue;
        }
        unsigned index=!strcmp(p.node,RP_KNEE) ? 1 : 0;
        Route &route=routes[index];
        IPAddress destination=(!route.known || millis()-route.seen>RP_STALE_MS)
                              ? IPAddress(192,168,4,255) : route.ip;
        if (udp.beginPacket(destination,RP_UDP_PORT)) {
            udp.write(reinterpret_cast<const uint8_t *>(uartLine.data),strlen(uartLine.data)); udp.endPacket();
        }
    }
    size_t n=rp_tx_span(&uartTx); int room=controller.availableForWrite();
    if (room>0 && n) {
        n=n<(size_t)room ? n : (size_t)room;
        rp_tx_pop(&uartTx,controller.write(uartTx.data+uartTx.tail,n));
    }
}
void pollWireless() {
    for (unsigned i=0;i<8;++i) { //Limiting to process 8 UDP messages
        int length=udp.parsePacket(); if (length<=0) break; //udp.parsePacket() — “Has a UDP message arrived?”
        if (length>=RP_CAP) { ++badRadio; udp.clear(); continue; } // bad radio - code increments it when an incoming message fails a check—for example, it is oversized, incompletely read, or has invalid contents.
        char frame[RP_CAP]; int n=udp.read(frame,sizeof(frame)-1); //udp.read() copies the message into frame
        if (n!=length) { ++badRadio; continue; }
        frame[n]=0; RpPacket p; // RpPacket- message data structure
        if (rp_parse(frame,(size_t)n,&p) && (p.type=='M' || p.type=='K' || p.type=='R') && //K - knee node
            strcmp(p.node,RP_BRIDGE) && udp.remotePort()==RP_UDP_PORT) {
            unsigned index=!strcmp(p.node,RP_KNEE) ? 1 : 0;
            routes[index].ip=udp.remoteIP(); routes[index].seen=millis(); routes[index].known=true;
            queueController(frame);
        } else if (n>0 && n<128 && frame[0]=='#') {
            bool printable=true;
            for (int j=0;j<n;++j) if (frame[j]<32 || frame[j]>126) printable=false;
            if (printable) Serial.println(frame); else ++badRadio;
        } else ++badRadio;
    }
}
void setup() {
    Serial.begin(115200);
    controller.setRxBufferSize(1024);
    controller.begin(RP_UART_BAUD,SERIAL_8N1,RP_BRIDGE_RX,RP_BRIDGE_TX);
    bridgeBoot=esp_random(); if (!bridgeBoot) bridgeBoot=1;
    WiFi.mode(WIFI_AP); //Wifi access point
    if (!WiFi.softAP(RP_SSID,RP_PASSWORD,RP_WIFI_CHANNEL) || !udp.begin(RP_UDP_PORT)) {
        Serial.println("Bridge network startup failed"); return;
    }
    Serial.printf("BRIDGE MAC=%s IP=%s UART RX16 TX17 115200 8N1\n",
        WiFi.softAPmacAddress().c_str(),WiFi.softAPIP().toString().c_str());
}
void loop() { pollController(); pollWireless(); delay(1); }
