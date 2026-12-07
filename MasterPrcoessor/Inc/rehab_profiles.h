#ifndef REHAB_PROFILES_H
#define REHAB_PROFILES_H
#include <stddef.h>
#include <stdint.h>

#define REHAB_PROFILE_COUNT 4

/* Only confirmed results contribute to these best values. */
typedef struct {
    uint32_t count;
    float knee, left, right, asymmetry, bestKnee, bestAsymmetry;
} RehabProfile;

typedef int (*RehabSaveProfile)(unsigned number,const RehabProfile *profile);
typedef int (*RehabWriteWord)(size_t word,uint32_t value);
typedef struct {
    const volatile uint32_t *words;
    size_t wordCount, next;
    RehabWriteWord write;
} RehabProfileStore;

#ifdef __cplusplus
extern "C" {
#endif
void RehabProfiles_Load(RehabProfileStore *store,RehabProfile profiles[REHAB_PROFILE_COUNT],
                        const volatile uint32_t *words,size_t wordCount,RehabWriteWord write);
/* 1 = saved, 0 = write failed, -1 = storage full. No automatic erase. */
int RehabProfiles_Save(RehabProfileStore *store,unsigned number,const RehabProfile *profile);
#ifdef __cplusplus
}
#endif
#endif
