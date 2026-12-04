#include <cassert>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>
#include <rehab_loadcell.h>
#include <rehab_knee.h>
#include <rehab_tx.h>
#include "rehab_central.h"

static uint32_t now;
static RehabCentral central;
static rehab::LoadCell *node;
static rehab::Knee *kneeNode=nullptr;
static rehab::Calibration saved;
static bool network,writeOK;
static unsigned writes;
static std::string output;
static std::vector<std::string> commands,replies;
static std::vector<RpPacket> results;

static int emit(int bridge,const char *data,size_t length) {
    if (bridge) commands.emplace_back(data,length);
    else output.append(data,length);
    return 1;
}
static bool persist(const rehab::Calibration &c) {
    if (!writeOK) return false;
    saved=c; ++writes; return true;
}
static void reply(const RpPacket &p) {
    results.push_back(p);
    char frame[RP_CAP]; assert(rp_format(&p,frame)); replies.emplace_back(frame);
}
static void deliver(const std::string &wire) {
    for (unsigned char ch:wire) RehabCentral_BridgeByte(&central,ch,now);
    RehabCentral_BridgeByte(&central,'\n',now);
}
static std::string wire(const RpPacket &p) {
    char frame[RP_CAP]; assert(rp_format(&p,frame)); return frame;
}
static void pump() {
    for (const auto &frame:commands) if (network) {
        RpLine line={};
        for (unsigned char ch:frame) if (rp_line_byte(&line,ch)==1) {
            RpPacket p; assert(rp_parse(line.data,strlen(line.data),&p));
            if (!strcmp(p.node,RP_BRIDGE)) {
                RpPacket answer=p; answer.type='R'; answer.boot=222;
                strcpy(answer.code,"OK"); reply(answer);
            } else if (!strcmp(p.node,RP_KNEE)) {
                if (kneeNode) kneeNode->command(p,now);
            } else node->command(p,now);
        }
    }
    commands.clear();
    for (const auto &frame:replies) if (network) deliver(frame);
    replies.clear();
}
static void console(const std::string &s) {
    for (unsigned char ch:s+"\r\n") RehabCentral_ConsoleByte(&central,ch,now);
    pump();
}
static void advance(int32_t raw,unsigned samples=1,bool adc=true,uint32_t period=100) {
    for (unsigned i=0;i<samples;++i) {
        now+=period;
        if (adc) node->onRaw(raw,now);
        if (kneeNode) { kneeNode->onAngles(10,45,now); kneeNode->poll(now); }
        node->poll(now); pump(); RehabCentral_Poll(&central,now); pump();
    }
}
static bool has(const std::string &s) { return output.find(s)!=std::string::npos; }
static void init(rehab::LoadCell &n) {
    node=&n; n.save=persist; n.reply=reply;
    kneeNode=nullptr;
    now=100; commands.clear(); replies.clear(); results.clear(); output.clear();
    network=writeOK=true; writes=0; saved={};
    RehabCentral_Init(&central,98765,emit);
    central.verbose=1;
    advance(126000,10);
}
static void testRequestedAverages(double sign) {
    rehab::LoadCell n(1234); init(n);
    assert(results.empty() && !central.seen && !central.waiting); // No startup polling.
    advance(199999,100);
    assert(results.empty() && !has("TEL,"));
    console("STATUS");
    assert(central.waiting && n.busy && !has("STATUS,rx_ms="));
    advance(126000,31);
    assert(results.empty()); // A full fresh acquisition is required.
    advance(126000);
    assert(results.size()==1 && !central.waiting);
    assert(has("raw=126000,grams=NA,valid=0,state=UNTARED"));
    assert(has("samples=32"));
    size_t count=results.size(); advance(126000,100);
    assert(results.size()==count); // No unsolicited radio/console telemetry.
    console("CAL 500"); assert(has("origin=NODE,code=NO_TARE"));
    console("TARE"); console("CAL 500");
    assert(has("origin=CONTROLLER,code=BUSY"));
    advance(126000,32);
    assert(n.tared && !n.calibrated && writes==0);
    int32_t load=126000+(int32_t)(sign*1250);
    console("CAL 500");
    for (unsigned i=0;i<32;++i) advance(load+(i%2 ? 50 : -50));
    assert(n.calibrated && writes==1 && rehab::validCalibration(saved));
    assert(std::fabs(n.factor-sign*2.5)<1e-9);
    assert(has("op=CAL,origin=NODE,code=OK") && has("persisted=1"));
    console("READ"); advance(load,32);
    assert(has("grams=500.000,valid=1") && !central.waiting);
    console("READ LOAD"); advance(126000+(int32_t)(sign*25),32);
    assert(has("grams=10.000,valid=1")); // Small load not gated by placement.
    console("STATUS"); advance(126000,32);
    assert(has("grams=0.000,valid=1") || has("grams=-0.000,valid=1"));
    auto corrupt=saved; corrupt.offset+=1;
    rehab::LoadCell bad(56); bad.restore(corrupt); assert(!bad.calibrated);
    rehab::LoadCell rebooted(5678); rebooted.restore(saved);
    rebooted.save=persist; rebooted.reply=reply; node=&rebooted;
    advance(load,10);
    console("STATUS"); advance(load,32);
    assert(rebooted.calibrated && has("boot=5678"));
    assert(std::fabs(central.latest.grams-500)<1e-9); // Loaded reboot does not tare.
    console("READ KNEE"); advance(126000,85);
    assert(has("origin=CONTROLLER,code=TIMEOUT"));
    assert(!central.waiting);
}
static void testFixedCalibrationAndStreaming() {
    rehab::LoadCell n(22); init(n);
    assert(!n.configureFixed(126000,0,100));
    assert(!n.configureFixed(NAN,2.5,100));
    assert(!n.configureFixed(126000,2.5,-1));
    assert(n.configureFixed(126000,2.5,100));
    console("STATUS"); advance(127250,32);
    assert(has("grams=500.000,valid=1") && writes==0);
    output.clear(); console("STREAM ON");
    advance(127250,101);
    assert(results.size()>=3 && has("TEL,") && n.busy);
    // Stop the sequence, but let its one already-requested acquisition complete.
    console("STREAM OFF"); advance(127250,40);
    assert(!central.waiting && !n.busy);
    size_t count=results.size(); output.clear(); advance(127250,100);
    assert(results.size()==count && !has("TEL,") && writes==0);
    n.configureFixed(126000,-2.5,100);
    console("READ"); advance(124750,32);
    assert(has("grams=500.000,valid=1"));
}
static void testFailuresAndCorrelation() {
    rehab::LoadCell n(42); init(n);
    console("STATUS"); advance(126000,32);
    RpPacket old=results.back();
    console("STATUS"); uint32_t id=central.pending.id;
    output.clear(); deliver(wire(old));
    assert(central.waiting && central.pending.id==id && !has("STATUS,rx_ms="));
    advance(126000,32); assert(!central.waiting);
    output.clear(); deliver(wire(results.back())); assert(!has("STATUS,rx_ms="));
    console("TARE"); network=false; advance(126000,85);
    assert(has("origin=CONTROLLER,code=TIMEOUT") && !central.waiting);
    network=true; output.clear();
    console("STATUS"); advance(126000,32); assert(!central.waiting);
    advance(8388607); console("READ");
    assert(has("op=READ,origin=NODE,code=SATURATED") && !central.waiting);
    advance(126000,10); console("STATUS"); advance(0,12,false);
    assert(has("origin=NODE,code=TIMEOUT") && !central.waiting);
    advance(126000,10); console("READ");
    advance(126000,8,true,900); // ADC keeps arriving, acquisition never finishes.
    assert(!central.waiting && has("op=READ,origin=NODE,code=TIMEOUT"));
    console("READ"); advance(126000,31);
    advance(126000,1,true,2900); // Final conversion exactly at the 6 s deadline.
    assert(!central.waiting && !strcmp(results.back().code,"TIMEOUT"));
    advance(126000,10); console("STATUS");
    RpPacket unsolicited=old; unsolicited.id=central.pending.id+100;
    deliver(wire(unsolicited)); assert(central.waiting);
    advance(126000,32); assert(!central.waiting);
    // Pending command for the old boot returns OLD_BOOT after node replacement.
    rehab::LoadCell changed(43); changed.reply=reply; node=&changed;
    advance(126000,10); console("TARE");
    assert(!central.waiting && has("code=OLD_BOOT"));
    console("STATUS"); advance(126000,32); assert(central.latest.boot==43);
}
static void testNoisePersistenceAndDuplicates() {
    rehab::LoadCell n(12); init(n);
    console("STATUS"); advance(126000,32);
    RpPacket duplicate={}; duplicate.type='C'; duplicate.boot=0;
    duplicate.session=central.session; duplicate.id=central.latest.id;
    strcpy(duplicate.op,"READ");
    size_t count=results.size();
    n.command(duplicate,now); pump();
    assert(!n.busy && results.size()==count+1); // Cached response, no second acquisition.
    console("TARE"); advance(126000,32);
    console("CAL 500"); advance(126000,32);
    assert(has("code=NOISY") && !n.calibrated);
    console("CAL 500"); writeOK=false; advance(127250,32);
    assert(n.calibrated && has("code=PERSIST_FAILED") && writes==0);
    console("READ");
    for (unsigned i=0;i<32;++i) advance(127250+(i%2 ? 200 : -200));
    assert(has("op=READ,origin=NODE,code=NOISY") && !central.waiting);
    console("READ");
    for (unsigned i=0;i<32;++i) advance(126000+(i%2 ? 2000 : -2000));
    assert(has("op=READ,origin=NODE,code=NOISY") && !central.waiting);
}
static void testFraming() {
    RpPacket p={}; p.type='M'; p.boot=1; p.session=2; p.id=3;
    p.raw=-12345; p.sensor=RP_OK; p.tare=p.cal=1; p.grams=-0.125;
    std::string good=wire(p); RpPacket parsed;
    assert(rp_parse(good.data(),good.size(),&parsed) && parsed.raw==-12345);
    for (size_t i=0;i<good.size();++i) {
        std::string bad=good; bad[i]^=1;
        assert(!rp_parse(bad.data(),bad.size(),&parsed));
        assert(!rp_parse(good.data(),i,&parsed));
    }
    RpLine line={}; unsigned ready=0;
    for (unsigned char ch:std::string(400,'X')+"\n"+good+"\n"+good+"\r\n") {
        int r=rp_line_byte(&line,ch);
        if (r==1) { assert(rp_parse(line.data,strlen(line.data),&parsed)); ++ready; }
    }
    assert(ready==2);
    p={}; p.type='C'; p.session=1; p.id=1; strcpy(p.op,"READ");
    good=wire(p); assert(rp_parse(good.data(),good.size(),&parsed) && !parsed.boot);
    strcpy(p.op,"TARE"); good=wire(p);
    assert(!rp_parse(good.data(),good.size(),&parsed)); // Only READ supports discovery.
    rehab::LoadCell n(1); init(n);
    console(std::string(400,'X')+"TARE"); assert(!central.waiting);
    console("READ"); advance(126000,32); assert(!central.waiting);
    RpTx tx={}; std::string large(RP_TX_CAP,'x');
    assert(!rp_tx_put(&tx,large.data(),large.size()) && tx.dropped==1);
}
static void testConsoleEditing() {
    rehab::LoadCell n(71); init(n); output.clear();
    console(std::string("HEX")+char(8)+"LP");
    assert(has("CMD,PING") && !has("LINE_TOO_LONG_OR_INVALID"));
    output.clear(); console(std::string("HEXX")+char(127)+char(127)+"LP");
    assert(has("CMD,PING"));
    output.clear(); console(std::string("wrong")+char(21)+"HELP");
    assert(has("CMD,PING"));
    output.clear();
    for (unsigned char ch:std::string("HELP\rHELP\nHELP\r\n"))
        RehabCentral_ConsoleByte(&central,ch,now);
    size_t matches=0,pos=0;
    while ((pos=output.find("CMD,PING",pos))!=std::string::npos) { ++matches; ++pos; }
    assert(matches==3);
    output.clear();
    console(std::string(400,'X')+char(8)+"HELP");
    assert(!has("CMD,PING") && has("LINE_TOO_LONG_OR_INVALID"));
    output.clear(); console(std::string("bad")+char(1)+char(3)+"HELP");
    assert(has("CMD,PING"));
    RpLine strict={};
    for (unsigned char ch:std::string("wire")+char(8)+"\n") {
        int result=rp_line_byte(&strict,ch);
        if (ch=='\n') assert(result==-1);
    }
}
static void testImportedReferenceAndCleanConsole() {
    rehab::LoadCell n(101); init(n); central.verbose=0; output.clear();
    assert(n.configureFactor(-1864.0/5000.0));
    assert(!n.tared && !n.calibrated);
    console("READ"); advance(126000,32);
    assert(has(",NA,TARE_REQUIRED") && writes==0);
    console("PING"); assert(has("PONG,STM32\r\n"));
    console("PING BRIDGE"); assert(has("PONG,BR01,"));
    console("PING LOAD"); assert(has("PONG,LC01,"));
    console("TARE"); advance(126000,32);
    assert(n.tared && n.calibrated && writes==1);
    assert(std::fabs(n.factor+0.3728)<1e-12);
    assert(has("ZERO,LC01,") && !has("REQUEST,"));
    output.clear(); console("READ");
    assert(output.empty()); advance(124136,32);
    assert(has("LOAD,") && has(",124136,5000.000,OK\r\n"));
    assert(output.find('\n')==output.size()-1 && output.size()<80);
    rehab::LoadCell restored(102); restored.configureFactor(-0.3728); restored.restore(saved);
    assert(restored.calibrated && restored.tared);
    restored.reply=reply; node=&restored; advance(124136,10);
    output.clear(); console("READ"); advance(124136,32);
    assert(has(",5000.000,OK"));
    output.clear(); console("HELP");
    for (size_t start=0;start<output.size();) {
        size_t end=output.find('\n',start); assert(end!=std::string::npos && end-start<80); start=end+1;
    }
}
static void testKneeRequestsAndRouting() {
    rehab::LoadCell n(201); init(n); n.configureFixed(126000,-0.3728,100);
    central.verbose=0;
    rehab::Knee knee(301); knee.reply=reply; kneeNode=&knee;
    knee.onAngles(10,30,now);
    output.clear(); console("PING KNEE"); assert(has("PONG,KN01,"));
    console("READ KNEE"); advance(126000,8);
    assert(has("KNEE,") && has(",10.00,45.00,NA,ZERO_REQUIRED"));
    console("ZERO KNEE"); advance(126000,8);
    assert(knee.calibrated && std::fabs(knee.zero-35)<1e-9);
    output.clear(); console("READ KNEE");
    for (int i=0;i<8;++i) { now+=20; knee.onAngles(10,60,now); pump(); }
    assert(!central.waiting && has(",10.00,60.00,15.00,OK"));
    // A valid but wrong-source packet cannot finish the pending load request.
    console("READ LOAD");
    RpPacket wrong={}; wrong.type='K'; strcpy(wrong.node,RP_KNEE); wrong.boot=301;
    wrong.session=central.session; wrong.id=central.pending.id;
    deliver(wire(wrong)); assert(central.waiting);
    advance(126000,32); assert(!central.waiting);
    output.clear(); console("READ KNEE"); knee.fault(); pump();
    assert(!central.waiting && has("ERROR,KN01,") && has("SENSOR_ERROR"));
    knee.onAngles(10,45,now);
    console("STREAM BOTH"); advance(126000,110);
    assert(has("LOAD,") && has("KNEE,"));
    console("STREAM OFF"); advance(126000,40);
    kneeNode=nullptr; output.clear(); console("READ KNEE"); advance(126000,85);
    assert(!central.waiting && has("ERROR,STM32,") && has("TIMEOUT"));
    output.clear(); console("READ LOAD"); advance(126000,32); assert(has("LOAD,"));
}
int main() {
    testImportedReferenceAndCleanConsole(); testKneeRequestsAndRouting();
    testConsoleEditing();
    testFraming(); testRequestedAverages(1); testRequestedAverages(-1);
    testFixedCalibrationAndStreaming(); testFailuresAndCorrelation();
    testNoisePersistenceAndDuplicates();
    std::cout << "PASS: one requested 32-sample average, idle silence, fixed calibration,\n"
                 "imported 5 kg/-1864 calibration, compact CSV, bridge/load/knee pings,\n"
                 "fresh knee averages, alignment zero and independent node routing,\n"
                 "signed/persisted calibration, loaded reboot, missing knee, sequential requests,\n"
                 "CRC/framing, unsolicited/duplicate/stale response rejection, busy,\n"
                 "ADC/noise faults, bounded acquisitions and failed persistence.\n";
}
