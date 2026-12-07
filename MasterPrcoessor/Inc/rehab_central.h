#ifndef REHAB_CENTRAL_H
#define REHAB_CENTRAL_H
#include "../../libraries/RehabPulse/src/rehab_protocol.h"
#include "rehab_profiles.h"

enum {
    REHAB_IDLE, REHAB_KNEE_READY, REHAB_KNEE_WAIT,
    REHAB_LEFT_READY, REHAB_LEFT_WAIT, REHAB_RIGHT_READY, REHAB_RIGHT_WAIT, REHAB_SAVE
};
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
    unsigned step, profile, haveKnee;
    uint32_t leftBoot;
    RehabProfile current, profiles[REHAB_PROFILE_COUNT];
    RehabSaveProfile saveProfile;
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
