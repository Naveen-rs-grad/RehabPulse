#include "rehab_profiles.h"
#include "../../libraries/RehabPulse/src/rehab_protocol.h"

#define PROFILE_MAGIC 0x52505031u
typedef struct {
    uint32_t magic, number;
    RehabProfile profile;
    uint32_t checksum;
} ProfileRecord;
#define RECORD_WORDS (sizeof(ProfileRecord)/sizeof(uint32_t))

static int valid(const RehabProfile *p) {
    return p->count && isfinite(p->knee) && p->knee>=0 && p->knee<=180 &&
        isfinite(p->left) && p->left>0 && p->left<=1e9 &&
        isfinite(p->right) && p->right>0 && p->right<=1e9 &&
        isfinite(p->asymmetry) && p->asymmetry>=0 && p->asymmetry<=100 &&
        isfinite(p->bestKnee) && p->bestKnee>=p->knee && p->bestKnee<=180 &&
        isfinite(p->bestAsymmetry) && p->bestAsymmetry>=0 && p->bestAsymmetry<=p->asymmetry;
}

void RehabProfiles_Load(RehabProfileStore *s,RehabProfile profiles[REHAB_PROFILE_COUNT],
                        const volatile uint32_t *words,size_t wordCount,RehabWriteWord write) {
    memset(profiles,0,sizeof(RehabProfile)*REHAB_PROFILE_COUNT);
    s->words=words; s->wordCount=wordCount; s->next=0; s->write=write;
    for (size_t at=0;at+RECORD_WORDS<=wordCount;at+=RECORD_WORDS) {
        uint32_t data[RECORD_WORDS]; unsigned occupied=0;
        for (size_t i=0;i<RECORD_WORDS;++i) {
            data[i]=words[at+i];
            if (data[i]!=UINT32_MAX) occupied=1;
        }
        if (occupied) s->next=at+RECORD_WORDS;
        ProfileRecord record; memcpy(&record,data,sizeof(record));
        if (record.magic==PROFILE_MAGIC && record.number>=1 && record.number<=REHAB_PROFILE_COUNT &&
            record.checksum==rp_crc((const char *)&record,offsetof(ProfileRecord,checksum)) &&
            valid(&record.profile)) profiles[record.number-1]=record.profile;
    }
}

int RehabProfiles_Save(RehabProfileStore *s,unsigned number,const RehabProfile *profile) {
    if (!s->write || number<1 || number>REHAB_PROFILE_COUNT || !valid(profile)) return 0;
    if (s->next+RECORD_WORDS>s->wordCount) return -1;
    ProfileRecord record={0};
    record.magic=PROFILE_MAGIC; record.number=number; record.profile=*profile;
    record.checksum=rp_crc((const char *)&record,offsetof(ProfileRecord,checksum));
    uint32_t data[RECORD_WORDS]; memcpy(data,&record,sizeof(data));
    size_t at=s->next; s->next+=RECORD_WORDS;
    /* Append a new record. Commit its magic LAST so an interrupted save cannot
       replace the previous good result. Never erase other saved profiles. */
    for (size_t i=1;i<RECORD_WORDS;++i)
        if (!s->write(at+i,data[i])) return 0;
    if (!s->write(at,data[0])) return 0;
    for (size_t i=0;i<RECORD_WORDS;++i)
        if (s->words[at+i]!=data[i]) return 0;
    return 1;
}
