#pragma once
#include "rehab_protocol.h"
namespace rehab {
class Knee {
public:
    static constexpr unsigned SAMPLES=8;
    uint32_t boot;
    bool calibrated=false,busy=false,healthy=false;
    double zero=0;
    void (*reply)(const RpPacket &)=nullptr;
    explicit Knee(uint32_t id):boot(id ? id : 1) {}
    void command(const RpPacket &p,uint32_t now) {
        if (strcmp(rp_node(&p),RP_KNEE)) return;
        for (unsigned i=0;i<cached;++i) if (cache[i].id==p.id && cache[i].session==p.session) {
            if (reply) reply(cache[i]);
            return;
        }
        if (busy && active.id==p.id && active.session==p.session) return;
        if (p.boot!=boot && (p.boot || (strcmp(p.op,"READ") && strcmp(p.op,"PING")))) {
            result(p,"OLD_BOOT"); return;
        }
        if (!strcmp(p.op,"PING")) { result(p,"OK"); return; }
        if (busy) { result(p,"BUSY"); return; }
        if (!healthy || now-lastGood>=1000) { result(p,"SENSOR_ERROR"); return; }
        active=p; began=now; count=0; busy=true;
        ts=tc=ss=sc=rs=rc=0;
    }
    void onAngles(double thigh,double shin,uint32_t now) {
        if (!isfinite(thigh) || !isfinite(shin)) { fault(); return; }
        healthy=true; lastGood=now;
        if (!busy) return;
        if (now-began>=2000) { complete("TIMEOUT"); return; }
        const double radians=3.14159265358979323846/180.0;
        ts+=sin(thigh*radians); tc+=cos(thigh*radians);
        ss+=sin(shin*radians); sc+=cos(shin*radians);
        double relative=wrap(shin-thigh);
        rs+=sin(relative*radians); rc+=cos(relative*radians);
        if (++count<SAMPLES) return;
        if (hypot(rs,rc)<SAMPLES*0.5) { complete("NOISY"); return; }
        double relativeMean=atan2(rs,rc)/radians;
        if (!strcmp(active.op,"ZERO")) {
            zero=relativeMean; calibrated=true; complete("OK"); return;
        }
        RpPacket p={}; p.type='K'; strcpy(p.node,RP_KNEE);
        p.boot=boot; p.seq=++sequence; p.ms=now; p.session=active.session; p.id=active.id;
        p.thigh=atan2(ts,tc)/radians; p.shin=atan2(ss,sc)/radians;
        p.cal=calibrated; p.angle=fabs(wrap(relativeMean-zero));
        busy=false; remember(p);
    }
    void fault() { healthy=false; if (busy) complete("SENSOR_ERROR"); }
    void poll(uint32_t now) {
        if (healthy && now-lastGood>=1000) fault();
        if (busy && now-began>=2000) complete("TIMEOUT");
    }
private:
    uint32_t began=0,lastGood=0,sequence=0;
    unsigned count=0,cached=0,next=0;
    double ts=0,tc=0,ss=0,sc=0,rs=0,rc=0;
    RpPacket active={},cache[4]={};
    static double wrap(double v) {
        while (v>180) v-=360;
        while (v< -180) v+=360;
        return v;
    }
    void remember(const RpPacket &p) {
        cache[next]=p; next=(next+1)%4; if (cached<4) ++cached;
        if (reply) reply(p);
    }
    void result(const RpPacket &request,const char *code) {
        RpPacket p={}; p.type='R'; strcpy(p.node,RP_KNEE); p.boot=boot;
        p.session=request.session; p.id=request.id; strcpy(p.op,request.op); strcpy(p.code,code);
        p.offset=zero; remember(p);
    }
    void complete(const char *code) { busy=false; result(active,code); }
};
}
