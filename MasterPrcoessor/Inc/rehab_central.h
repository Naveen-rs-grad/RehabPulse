#ifndef REHAB_CENTRAL_H
#define REHAB_CENTRAL_H
#include "../../libraries/RehabPulse/src/rehab_protocol.h"
typedef int (*RehabEmit)(int bridge,const char *data,size_t length);
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    RpLine consoleLine, bridgeLine;
    RpPacket latest, pending;
    RpPacket knee;
    uint32_t kneeAt;
    unsigned kneeSeen,verbose,streamMask,streamTurn;
    uint32_t receivedAt, goodAt, pendingAt, nextId, session;
    uint32_t nextPollAt;
    unsigned responseMode;
    uint32_t retiredBoot[4]; unsigned retiredCount,retiredSlot;
    unsigned seen, goodSeen, streaming, waiting;
    uint32_t malformed, ignored;
    RehabEmit emit;
} RehabCentral;
void RehabCentral_Init(RehabCentral *c,uint32_t session,RehabEmit emit);
void RehabCentral_ConsoleByte(RehabCentral *c,uint8_t byte,uint32_t now);
void RehabCentral_BridgeByte(RehabCentral *c,uint8_t byte,uint32_t now);
void RehabCentral_Poll(RehabCentral *c,uint32_t now);
#ifdef __cplusplus
}
#endif
#endif
