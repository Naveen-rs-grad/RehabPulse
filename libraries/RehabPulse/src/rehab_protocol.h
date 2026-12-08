#ifndef REHAB_PROTOCOL_H
#define REHAB_PROTOCOL_H
/* Shared C99/C++ wire contract. CRC-16/CCITT-FALSE, bounded ASCII CSV.
   All radio packets contain exactly one frame, without a trailing newline.
   UART uses the identical frame followed by LF. See docs/bench-test.txt. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <errno.h>
#include <limits.h>

#define RP_CAP 256
#define RP_NODE "LC01"
#define RP_KNEE "KN01"
#define RP_BRIDGE "BR01"
#define RP_STALE_MS 2000u
#define RP_COMMAND_MS 8000u
enum { RP_STARTING, RP_OK, RP_TIMEOUT, RP_SATURATED };
typedef struct {
    char type; uint32_t boot, seq, ms, session, id;
    int32_t raw; unsigned sensor, tare, cal, event, saved;
    double grams, mass, offset, factor, noise;
    double thigh, shin, angle;
    char node[5];
    char op[5], code[20];
} RpPacket;

typedef struct { char data[RP_CAP]; size_t used; int dropping; } RpLine;
/* 1 complete line, -1 discarded malformed/oversized line, 0 incomplete. */
static inline int rp_line_byte(RpLine *line, unsigned char ch) {
    if (ch == '\n') {
        int result = line->dropping ? -1 : (line->used ? 1 : 0);
        line->data[line->used] = 0;
        line->used = 0; line->dropping = 0;
        return result;
    }
    if (ch == '\r') return 0;
    if (ch < 32 || ch > 126) { line->dropping = 1; return 0; }
    if (!line->dropping) {
        if (line->used < RP_CAP - 1) line->data[line->used++] = (char)ch;
        else line->dropping = 1;
    }
    return 0;
}
static inline uint16_t rp_crc(const char *data, size_t n) {
    uint16_t crc = 0xffff;
    for (size_t i = 0; i < n; ++i) {
        crc ^= (uint16_t)((uint8_t)data[i] << 8);
        for (unsigned j = 0; j < 8; ++j)
            crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}
static inline int rp_finish(char *out, int n) {
    if (n <= 0 || n > RP_CAP - 6) return 0;
    return snprintf(out + n, RP_CAP - (size_t)n, "*%04X", rp_crc(out, (size_t)n)) == 5;
}
static inline int rp_u32(const char *s, uint32_t *v) {
    if (!s || !*s) return 0;
    for (const char *p = s; *p; ++p) if (*p < '0' || *p > '9') return 0;
    errno = 0; char *end;
    unsigned long long n = strtoull(s, &end, 10);
    if (errno || *end || n > UINT32_MAX) return 0;
    *v = (uint32_t)n; return 1;
}
static inline int rp_double(const char *s, double *v) {
    if (!s || !*s || *s == ' ' || *s == '\t') return 0;
    char *end; errno = 0;
    double n = strtod(s, &end);
    if (errno || end == s || *end || !isfinite(n)) return 0;
    *v = n; return 1;
}
static inline const char *rp_node(const RpPacket *p) { return p->node[0] ? p->node : RP_NODE; }
static inline int rp_op(const char *s) { return !strcmp(s,"TARE") || !strcmp(s,"CAL") || !strcmp(s,"READ") || !strcmp(s,"PING") || !strcmp(s,"ZERO"); }
static inline int rp_code(const char *s) {
    return !strcmp(s,"OK") || !strcmp(s,"BUSY") || !strcmp(s,"NO_TARE") ||
           !strcmp(s,"NOISY") || !strcmp(s,"TIMEOUT") || !strcmp(s,"SATURATED") ||
           !strcmp(s,"PERSIST_FAILED") || !strcmp(s,"OLD_BOOT") || !strcmp(s,"SENSOR_ERROR");
}
static inline int rp_parse(const char *in, size_t len, RpPacket *p) { //Parser - to extract info
    char buffer[RP_CAP], *t[14];
    if (len < 12 || len >= RP_CAP || memchr(in, 0, len)) return 0;
    if (in[len-5] != '*') return 0;
    unsigned crc = 0;
    for (size_t i = len-4; i < len; ++i) {
        unsigned char c = (unsigned char)in[i];
        unsigned nibble;
        if (c >= '0' && c <= '9') nibble = c-'0';
        else if (c >= 'A' && c <= 'F') nibble = c-'A'+10;
        else return 0;
        crc = (crc << 4) | nibble;
    }
    if (crc != rp_crc(in,len-5)) return 0;
    memcpy(buffer,in,len-5); buffer[len-5] = 0;
    size_t count = 1; t[0] = buffer;
    for (char *c = buffer; *c; ++c) if (*c == ',') {
        if (count >= 14) return 0;
        *c = 0; t[count++] = c+1;
    }
    for (size_t i = 0; i < count; ++i) if (!*t[i]) return 0;
    if (count < 4 || strcmp(t[0],"RP1") ||
        (strcmp(t[2],RP_NODE) && strcmp(t[2],RP_KNEE) && strcmp(t[2],RP_BRIDGE)) || strlen(t[1]) != 1) return 0;
    memset(p,0,sizeof(*p)); p->type = t[1][0];
    strcpy(p->node,t[2]);
    if (!rp_u32(t[3],&p->boot)) return 0;
    if (p->type == 'M' && count == 14 && p->boot && !strcmp(p->node,RP_NODE)) {
        uint32_t sensor,tare,cal,event;
        if (!rp_u32(t[4],&p->seq) || !rp_u32(t[5],&p->ms) ||
            !rp_u32(t[7],&sensor) || sensor > RP_SATURATED ||
            !rp_u32(t[8],&tare) || tare > 1 ||
            !rp_u32(t[9],&cal) || cal > 1 || (cal && !tare) ||
            !rp_u32(t[11],&event) || event > 2 ||
            !rp_u32(t[12],&p->session) || !p->session ||
            !rp_u32(t[13],&p->id) || !p->id) return 0;
        char *end; errno = 0; long raw = strtol(t[6],&end,10);
        if (errno || *end || raw < -8388608L || raw > 8388607L) return 0;
        p->raw = (int32_t)raw; p->sensor = sensor; p->tare = tare; p->cal = cal; p->event = event;
        int valid = sensor == RP_OK && cal;
        if (valid ? (!rp_double(t[10],&p->grams) || fabs(p->grams) > 1e9) : strcmp(t[10],"NA")) return 0;
        return 1;
    }
    if (p->type=='K' && count==12 && p->boot && !strcmp(p->node,RP_KNEE)) {
        uint32_t cal;
        if (!rp_u32(t[4],&p->seq) || !rp_u32(t[5],&p->ms) ||
            !rp_double(t[6],&p->thigh) || fabs(p->thigh)>180 ||
            !rp_double(t[7],&p->shin) || fabs(p->shin)>180 ||
            !rp_u32(t[9],&cal) || cal>1 ||
            !rp_u32(t[10],&p->session) || !p->session ||
            !rp_u32(t[11],&p->id) || !p->id) return 0;
        p->cal=cal; p->sensor=RP_OK;
        return cal ? rp_double(t[8],&p->angle) && p->angle>=0 && p->angle<=180 : !strcmp(t[8],"NA");
    }
    if (count < 8 || (p->type != 'C' && p->type != 'R') || !rp_u32(t[4],&p->session) ||
        !rp_u32(t[5],&p->id) || !p->session || !p->id || !rp_op(t[6])) return 0;
    strcpy(p->op,t[6]);
    if (!p->boot && (p->type!='C' || (strcmp(p->op,"READ") && strcmp(p->op,"PING")))) return 0;
    if (p->type == 'C' && count == 8) {
        if ((!strcmp(p->node,RP_BRIDGE) && strcmp(p->op,"PING")) ||
            (!strcmp(p->node,RP_KNEE) && strcmp(p->op,"READ") && strcmp(p->op,"ZERO") && strcmp(p->op,"PING")) ||
            (!strcmp(p->node,RP_NODE) && !strcmp(p->op,"ZERO"))) return 0;
        return rp_double(t[7],&p->mass) &&
               (strcmp(p->op,"CAL") ? p->mass == 0 : p->mass > 0 && p->mass <= 1e6);
    }
    if (p->type == 'R' && count == 12 && rp_code(t[7])) {
        uint32_t saved;
        if (!rp_double(t[8],&p->offset) || !rp_double(t[9],&p->factor) ||
            !rp_double(t[10],&p->noise) || p->noise < 0 ||
            !rp_u32(t[11],&saved) || saved > 1) return 0;
        strcpy(p->code,t[7]); p->saved = saved; return 1;
    }
    return 0;
}
static inline int rp_format(const RpPacket *p, char out[RP_CAP]) {
    int n = 0;
    if (p->type == 'M') {
        char weight[40] = "NA";
        if (p->sensor == RP_OK && p->cal) snprintf(weight,sizeof(weight),"%.3f",p->grams);
        n = snprintf(out,RP_CAP,"RP1,M," RP_NODE ",%lu,%lu,%lu,%ld,%u,%u,%u,%s,%u,%lu,%lu",
          (unsigned long)p->boot,(unsigned long)p->seq,(unsigned long)p->ms,
          (long)p->raw,p->sensor,p->tare,p->cal,weight,p->event,
          (unsigned long)p->session,(unsigned long)p->id);
    } else if (p->type == 'K') {
        char angle[24]="NA";
        if (p->cal) snprintf(angle,sizeof(angle),"%.3f",p->angle);
        n=snprintf(out,RP_CAP,"RP1,K," RP_KNEE ",%lu,%lu,%lu,%.3f,%.3f,%s,%u,%lu,%lu",
          (unsigned long)p->boot,(unsigned long)p->seq,(unsigned long)p->ms,p->thigh,p->shin,angle,p->cal,
          (unsigned long)p->session,(unsigned long)p->id);
    } else if (p->type == 'C') {
        n = snprintf(out,RP_CAP,"RP1,C,%s,%lu,%lu,%lu,%s,%.9g",rp_node(p),
          (unsigned long)p->boot,(unsigned long)p->session,(unsigned long)p->id,p->op,p->mass);
    } else if (p->type == 'R') {
        n = snprintf(out,RP_CAP,"RP1,R,%s,%lu,%lu,%lu,%s,%s,%.9g,%.12g,%.9g,%u",rp_node(p),
          (unsigned long)p->boot,(unsigned long)p->session,(unsigned long)p->id,p->op,p->code,
          p->offset,p->factor,p->noise,p->saved);
    }
    return rp_finish(out,n);
}
static inline const char *rp_sensor_name(unsigned s) {
    return s == RP_OK ? "OK" : s == RP_TIMEOUT ? "TIMEOUT" : s == RP_SATURATED ? "SATURATED" : "STARTING";
}
#endif
