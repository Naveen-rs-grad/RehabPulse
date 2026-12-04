#ifndef REHAB_TX_H
#define REHAB_TX_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define RP_TX_CAP 4096
typedef struct { uint8_t data[RP_TX_CAP]; volatile uint16_t head,tail; uint32_t dropped; } RpTx;
static inline int rp_tx_put(RpTx *q,const char *data,size_t n) {
    uint16_t tail = q->tail;
    size_t used = (q->head + RP_TX_CAP - tail) % RP_TX_CAP;
    if (n > RP_TX_CAP-1-used) { ++q->dropped; return 0; }
    for (size_t i=0;i<n;++i) q->data[(q->head+i)%RP_TX_CAP]=(uint8_t)data[i];
    q->head=(uint16_t)((q->head+n)%RP_TX_CAP); return 1;
}
static inline size_t rp_tx_span(const RpTx *q) {
    return q->head >= q->tail ? q->head-q->tail : RP_TX_CAP-q->tail;
}
static inline void rp_tx_pop(RpTx *q,size_t n) { q->tail=(uint16_t)((q->tail+n)%RP_TX_CAP); }
#endif
