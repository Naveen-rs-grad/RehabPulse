#include "rehab_central.h"
#include <stdarg.h>
#include <ctype.h>

static void console(RehabCentral *c,const char *format,...) {
    char line[384]; va_list args;
    va_start(args,format);
    int n=vsnprintf(line,sizeof(line)-2,format,args); va_end(args);
    if (n<0 || (size_t)n>=sizeof(line)-2) return;
    line[n++]='\r'; line[n++]='\n'; c->emit(0,line,(size_t)n);
}
static int fresh(const RehabCentral *c,uint32_t now) {
    return c->seen && now-c->receivedAt<=RP_STALE_MS;
}
static void showMeasurement(RehabCentral *c,const char *prefix,uint32_t now) {
    char grams[40]="NA",age[24]="NA";
    int live=fresh(c,now);
    int valid=live && c->latest.sensor==RP_OK && c->latest.cal;
    if (valid) snprintf(grams,sizeof(grams),"%.3f",c->latest.grams);
    if (c->seen) snprintf(age,sizeof(age),"%lu",(unsigned long)(now-c->receivedAt));
    const char *state=!c->seen ? "NO_DATA" : !live ? "STALE" :
        c->latest.sensor!=RP_OK ? rp_sensor_name(c->latest.sensor) :
        !c->latest.tare ? "UNTARED" : !c->latest.cal ? "UNCALIBRATED" : "CALIBRATED";
    if (!c->verbose) {
        console(c,"LOAD,%lu,%lu,%lu,%ld,%s,%s",(unsigned long)c->receivedAt,
                (unsigned long)c->latest.id,(unsigned long)c->latest.seq,(long)c->latest.raw,
                grams,valid ? "OK" : live && c->latest.sensor==RP_OK && !c->latest.tare ? "TARE_REQUIRED" : state);
        return;
    }
    console(c,"%s,rx_ms=%lu,node=" RP_NODE ",boot=%lu,node_ms=%lu,seq=%lu,raw=%ld,grams=%s,valid=%u,state=%s,sensor=%s,fresh=%u,age_ms=%s,tare=%u,cal=%u,event=%u,id=%lu,samples=32",
        prefix,(unsigned long)c->receivedAt,(unsigned long)c->latest.boot,
        (unsigned long)c->latest.ms,(unsigned long)c->latest.seq,(long)c->latest.raw,grams,
        (unsigned)valid,state,c->seen ? rp_sensor_name(c->latest.sensor) : "NA",
        (unsigned)live,age,c->latest.tare,c->latest.cal,c->latest.event,
        (unsigned long)c->latest.id);
}
static void showKnee(RehabCentral *c) {
    char angle[24]="NA";
    if (c->knee.cal) snprintf(angle,sizeof(angle),"%.2f",c->knee.angle);
    console(c,"KNEE,%lu,%lu,%lu,%.2f,%.2f,%s,%s",
        (unsigned long)c->kneeAt,(unsigned long)c->knee.id,(unsigned long)c->knee.seq,
        c->knee.thigh,c->knee.shin,angle,c->knee.cal ? "OK" : "ZERO_REQUIRED");
}
static void error(RehabCentral *c,const char *node,const char *op,uint32_t id,const char *code) {
    if (c->verbose) console(c,"REPLY,node=%s,id=%lu,op=%s,origin=%s,code=%s",
        node,(unsigned long)id,op,!strcmp(node,"STM32") ? "CONTROLLER" : "NODE",code);
    else console(c,"ERROR,%s,%lu,%s,%s",node,(unsigned long)id,op,code);
}
static int startRequest(RehabCentral *c,const char *node,const char *op,double mass,unsigned mode,uint32_t now) {
    if (c->nextId==UINT32_MAX) {
        error(c,"STM32",op,0,"ID_EXHAUSTED"); c->streaming=0; return 0;
    }
    RpPacket request={0}; request.type='C';
    strcpy(request.node,node);
    request.boot=(!strcmp(op,"READ") || !strcmp(op,"PING")) ? 0 :
                 !strcmp(node,RP_KNEE) ? c->knee.boot : c->latest.boot;
    request.id=++c->nextId; request.session=c->session; request.mass=mass;
    strcpy(request.op,op);
    char wire[RP_CAP+1];
    if (!rp_format(&request,wire)) return 0;
    size_t len=strlen(wire); wire[len++]='\n';
    if (!c->emit(1,wire,len)) {
        error(c,"STM32",op,request.id,"TX_FULL"); c->nextPollAt=now+1000; return 0;
    }
    c->pending=request; c->pendingAt=now; c->waiting=1; c->responseMode=mode;
    if (c->verbose) console(c,"REQUEST,node=%s,session=%lu,id=%lu,op=%s,state=WAITING",
            node,(unsigned long)request.session,(unsigned long)request.id,request.op);
    return 1;
}
void RehabCentral_Init(RehabCentral *c,uint32_t session,RehabEmit emit) {
    memset(c,0,sizeof(*c)); c->session=session ? session : 1; c->emit=emit;
    c->streamMask=1;
    console(c,"READY,STM32,115200");
}
void RehabCentral_Poll(RehabCentral *c,uint32_t now) {
    if (c->waiting && now-c->pendingAt>=RP_COMMAND_MS) {
        error(c,"STM32",c->pending.op,c->pending.id,"TIMEOUT");
        if (c->verbose && c->responseMode==1) showMeasurement(c,"STATUS",now);
        c->waiting=0; c->nextPollAt=now+1000;
    }
    if (!c->waiting && c->streaming && (uint32_t)(now-c->nextPollAt)<0x80000000u) {
        unsigned which=c->streamMask==3 ? (c->streamTurn++%2 ? 2 : 1) : c->streamMask;
        startRequest(c,which==2 ? RP_KNEE : RP_NODE,"READ",0,3,now);
    }
}
static void command(RehabCentral *c,char *line,uint32_t now) {
    while (*line==' ' || *line=='\t') ++line;
    size_t n=strlen(line);
    while (n && isspace((unsigned char)line[n-1])) line[--n]=0;
    if (!n) return;
    for (char *p=line;*p;++p) *p=(char)toupper((unsigned char)*p);
    if (!strcmp(line,"DEBUG ON") || !strcmp(line,"DEBUG OFF")) {
        c->verbose=!strcmp(line,"DEBUG ON"); console(c,"OK,DEBUG,%s",c->verbose ? "ON" : "OFF"); return;
    }
    if (!strcmp(line,"HELP")) {
        console(c,"CMD,PING [BRIDGE|LOAD|KNEE]");
        console(c,"CMD,STATUS [KNEE]");
        console(c,"CMD,READ [LOAD|KNEE]");
        console(c,"CMD,TARE");
        console(c,"CMD,ZERO KNEE");
        console(c,"CMD,STREAM ON|OFF|LOAD|KNEE|BOTH");
        console(c,"CMD,DEBUG ON|OFF");
        console(c,"CMD,CAL <grams> (optional)");
        return;
    }
    if (!strcmp(line,"PING")) { console(c,"PONG,STM32"); return; }
    if (!strcmp(line,"STREAM ON") || !strcmp(line,"STREAM OFF") ||
        !strcmp(line,"STREAM LOAD") || !strcmp(line,"STREAM KNEE") || !strcmp(line,"STREAM BOTH")) {
        if (!strcmp(line,"STREAM LOAD")) c->streamMask=1;
        if (!strcmp(line,"STREAM KNEE")) c->streamMask=2;
        if (!strcmp(line,"STREAM BOTH")) { c->streamMask=3; c->streamTurn=0; }
        c->streaming=strcmp(line,"STREAM OFF")!=0; c->nextPollAt=now;
        console(c,"OK,STREAM,%s",!c->streaming ? "OFF" :
                c->streamMask==3 ? "BOTH" : c->streamMask==2 ? "KNEE" : "LOAD"); return;
    }
    const char *node=RP_NODE,*op=0;
    unsigned mode=0; double mass=0;
    if (!strcmp(line,"STATUS") || !strcmp(line,"STATUS LOAD")) { op="READ"; mode=1; }
    else if (!strcmp(line,"STATUS KNEE")) { node=RP_KNEE; op="READ"; mode=1; }
    else if (!strcmp(line,"READ") || !strcmp(line,"READ LOAD")) { op="READ"; mode=2; }
    else if (!strcmp(line,"READ KNEE")) { node=RP_KNEE; op="READ"; mode=2; }
    else if (!strcmp(line,"PING BRIDGE")) { node=RP_BRIDGE; op="PING"; }
    else if (!strcmp(line,"PING LOAD")) op="PING";
    else if (!strcmp(line,"PING KNEE")) { node=RP_KNEE; op="PING"; }
    else if (!strcmp(line,"ZERO KNEE")) { node=RP_KNEE; op="ZERO"; }
    else if (!strcmp(line,"TARE")) op="TARE";
    else if (!strncmp(line,"CAL ",4) && rp_double(line+4,&mass) && mass>0 && mass<=1e6) op="CAL";
    if (!op) { error(c,"STM32","COMMAND",0,"SYNTAX"); return; }
    if (c->waiting) { error(c,"STM32",op,0,"BUSY"); return; }
    if (strcmp(op,"READ") && strcmp(op,"PING") &&
        ((!strcmp(node,RP_NODE) && !c->latest.boot) || (!strcmp(node,RP_KNEE) && !c->knee.boot))) {
        error(c,"STM32",op,0,"NODE_UNKNOWN"); return;
    }
    startRequest(c,node,op,mass,mode,now);
}
void RehabCentral_ConsoleByte(RehabCentral *c,uint8_t byte,uint32_t now) {
    /* Human console editing only; keep the bridge wire parser strict. */
    if (byte==8 || byte==127) {  // Backspace and DEL, depending on terminal setup.
        if (!c->consoleLine.dropping && c->consoleLine.used) --c->consoleLine.used;
        return;
    }
    if (byte==21 && !c->consoleLine.dropping) { c->consoleLine.used=0; return; } // Ctrl-U
    if (byte==3) {  // Ctrl-C cancels input, including a discarded/overflowed line.
        memset(&c->consoleLine,0,sizeof(c->consoleLine));
        return;
    }
    if (byte=='\t') byte=' ';
    if (byte=='\r') byte='\n';  // CR, LF and CRLF all submit once.
    int complete=rp_line_byte(&c->consoleLine,byte);
    if (complete==1) command(c,c->consoleLine.data,now);
    else if (complete<0) error(c,"STM32","CONSOLE",0,"LINE_TOO_LONG_OR_INVALID");
}
void RehabCentral_BridgeByte(RehabCentral *c,uint8_t byte,uint32_t now) {
    int complete=rp_line_byte(&c->bridgeLine,byte);
    if (!complete) return;
    if (complete<0) { ++c->malformed; return; }
    RpPacket p;
    if (!rp_parse(c->bridgeLine.data,strlen(c->bridgeLine.data),&p) ||
        (p.type!='M' && p.type!='K' && p.type!='R')) { ++c->malformed; return; }
    if (!c->waiting || now-c->pendingAt>=RP_COMMAND_MS ||
        p.session!=c->pending.session || p.id!=c->pending.id ||
        strcmp(p.node,rp_node(&c->pending))) { ++c->ignored; return; }
    int reading=!strcmp(c->pending.op,"READ"),ping=!strcmp(c->pending.op,"PING");
    if (p.type=='M' || p.type=='K') {
        if (!reading) { ++c->ignored; return; }
        if (p.type=='M') {
            c->latest=p; c->receivedAt=now; c->seen=1;
            if (p.sensor==RP_OK) { c->goodAt=now; c->goodSeen=1; }
            if (c->responseMode==1 || c->responseMode==2 || c->streaming)
                showMeasurement(c,c->responseMode==1 ? "STATUS" : "TEL",now);
        } else {
            c->knee=p; c->kneeAt=now; c->kneeSeen=1;
            if (c->responseMode==1 || c->responseMode==2 || c->streaming) showKnee(c);
        }
    } else {
        if (strcmp(p.op,c->pending.op) ||
            (!reading && !ping && p.boot!=c->pending.boot && strcmp(p.code,"OLD_BOOT"))) {
            ++c->ignored; return;
        }
        if (!strcmp(p.node,RP_NODE)) c->latest.boot=p.boot;
        if (!strcmp(p.node,RP_KNEE)) c->knee.boot=p.boot;
        if (strcmp(p.code,"OK")) {
            error(c,p.node,p.op,p.id,p.code);
            if (reading) {
                if (!strcmp(p.node,RP_NODE)) c->seen=0; else c->kneeSeen=0;
            }
        } else if (ping) console(c,"PONG,%s,%lu,%lu",p.node,(unsigned long)p.id,(unsigned long)now);
        else if (c->verbose) console(c,"REPLY,node=%s,id=%lu,op=%s,origin=NODE,code=%s,offset=%.6f,counts_per_g=%.9g,noise_counts=%.3f,persisted=%u",
            p.node,(unsigned long)p.id,p.op,p.code,p.offset,p.factor,p.noise,p.saved);
        else console(c,"%s,%s,%lu,%.3f,%.9g,%.1f,%u",
            !strcmp(p.op,"CAL") ? "CAL" : "ZERO",p.node,(unsigned long)p.id,p.offset,p.factor,p.noise,p.saved);
    }
    c->waiting=0; c->nextPollAt=now+100;
}

