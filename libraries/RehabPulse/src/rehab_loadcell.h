#pragma once
#include "rehab_protocol.h"
#include <algorithm>

namespace rehab {
struct Calibration {
    uint32_t magic, version;
    double offset, factor, noise;
    uint32_t checksum;
};
inline bool validCalibration(const Calibration &c) {
    return c.magic == 0x52504341 && c.version == 1 &&
           isfinite(c.offset) && fabs(c.offset) <= 8388608 &&
           isfinite(c.factor) && fabs(c.factor) > 1e-9 &&
           isfinite(c.noise) && c.noise >= 0 &&
           c.checksum == rp_crc(reinterpret_cast<const char *>(&c),offsetof(Calibration,checksum));
}
class LoadCell {
public:
    static constexpr unsigned ACQUIRE_SAMPLES = 32;
    static constexpr uint32_t ACQUIRE_TIMEOUT_MS = 6000;
    uint32_t boot;
    unsigned sensor = RP_STARTING;
    int32_t raw = 0;
    bool tared = false, calibrated = false, busy = false;
    double offset = 0, factor = 0, noise = 0;
    bool (*save)(const Calibration &) = nullptr;
    void (*reply)(const RpPacket &) = nullptr;

    explicit LoadCell(uint32_t nonce) : boot(nonce ? nonce : 1) {}
    bool configureFactor(double countsPerGram) {
        if (!isfinite(countsPerGram) || fabs(countsPerGram)<=1e-9) return false;
        factor=countsPerGram; calibrated=tared; return true;
    }
    bool configureFixed(double emptyOffset,double countsPerGram,double spread) {
        if (!isfinite(emptyOffset) || fabs(emptyOffset)>8388608 ||
            !isfinite(countsPerGram) || fabs(countsPerGram)<=1e-9 ||
            !isfinite(spread) || spread<0) return false;
        offset=emptyOffset; factor=countsPerGram; noise=spread;
        tared=calibrated=true;
        return true;
    }
    void restore(const Calibration &c) {
        if (!validCalibration(c)) return;
        offset = c.offset; factor = c.factor; noise = c.noise;
        tared = calibrated = true;
    }
    void command(const RpPacket &p, uint32_t now) {
        if (strcmp(rp_node(&p),RP_NODE)) return;
        for (unsigned i = 0; i < cachedCount; ++i) {
            if (cache[i].session == p.session && cache[i].id == p.id) {
                if (reply) reply(cache[i]);
                return;
            }
        }
        if (busy && request.session == p.session && request.id == p.id) return;
        if (p.boot != boot && (p.boot || (strcmp(p.op,"READ") && strcmp(p.op,"PING")))) { reject(p,"OLD_BOOT"); return; }
        if (!strcmp(p.op,"PING")) { reject(p,"OK"); return; }
        if (busy) { reject(p,"BUSY"); return; }
        if (sensor == RP_SATURATED) { reject(p,"SATURATED"); return; }
        if (sensor != RP_OK || now - lastAdcMs >= 1000) { reject(p,"TIMEOUT"); return; }
        if (!strcmp(p.op,"CAL") && !tared) { reject(p,"NO_TARE"); return; }
        request = p; acquisitionStart = now; acquired = 0; busy = true;
    }
    void onRaw(int32_t reading, uint32_t now) {
        lastAdcMs = now; raw = reading;
        if (reading == -8388608 || reading == 8388607) {
            sensor = RP_SATURATED; count = slot = 0;
            if (busy) complete("SATURATED",false);
            return;
        }
        sensor = RP_OK;
        history[slot] = reading; slot = (slot + 1) % 8;
        if (count < 8) ++count;
        if (busy && now-acquisitionStart>=ACQUIRE_TIMEOUT_MS) complete("TIMEOUT",false);
        if (busy) {
            acquisition[acquired++] = reading;
            if (acquired == ACQUIRE_SAMPLES) finish();
        }
        updatePlacement();
    }
    void poll(uint32_t now) {
        if (now - lastAdcMs >= 1000) {
            sensor = RP_TIMEOUT; count = slot = 0;
            if (busy) complete("TIMEOUT",false);
        }
        if (busy && now - acquisitionStart >= ACQUIRE_TIMEOUT_MS) complete("TIMEOUT",false);
    }
    RpPacket measurement(uint32_t now, uint32_t seq) {
        RpPacket p = {};
        p.type = 'M'; p.boot = boot; p.seq = seq;
        p.ms = sensor == RP_OK ? lastAdcMs : now; p.raw = raw;
        p.sensor = sensor; p.tare = tared; p.cal = calibrated;
        p.grams = calibrated ? (filtered() - offset) / factor : 0;
        // Keep the wire representable even for an invalid/unusable stored factor.
        if (sensor == RP_OK && calibrated && fabs(p.grams) > 1e9) p.sensor = RP_SATURATED;
        p.event = pendingEvent; pendingEvent = 0;
        return p;
    }
private:
    int32_t acquisition[ACQUIRE_SAMPLES] = {}, history[8] = {};
    unsigned acquired = 0, count = 0, slot = 0, confirmations = 0;
    uint32_t acquisitionStart = 0, lastAdcMs = 0;
    RpPacket request = {}, cache[4] = {};
    unsigned cachedCount = 0, cacheSlot = 0, pendingEvent = 0;
    bool placed = false;
    uint32_t measurementSequence = 0;
    double filtered() const {
        if (!count) return raw;
        int64_t sum = 0;
        for (unsigned i = 0; i < count; ++i) sum += history[i];
        return static_cast<double>(sum) / count;
    }
    void updatePlacement() {
        if (!calibrated || count < 8 || busy) { confirmations = 0; return; }
        double grams = (filtered() - offset) / factor;
        double noiseGrams = noise / fabs(factor);
        bool transition = placed ? grams <= fmax(10.0,2*noiseGrams)
                                 : grams >= fmax(20.0,4*noiseGrams);
        confirmations = transition ? confirmations + 1 : 0;
        if (confirmations >= 3) {
            placed = !placed; pendingEvent = placed ? 1 : 2; confirmations = 0;
        }
    }
    bool persist() {
        if (!calibrated) return false;
        Calibration c = {};
        c.magic = 0x52504341; c.version = 1;
        c.offset = offset; c.factor = factor; c.noise = noise;
        c.checksum = rp_crc(reinterpret_cast<const char *>(&c),offsetof(Calibration,checksum));
        return save && save(c);
    }
    void emit(const RpPacket &p, const char *code, bool saved) {
        RpPacket result = {};
        result.type = 'R'; result.boot = boot; result.session = p.session; result.id = p.id;
        strcpy(result.op,p.op); strncpy(result.code,code,sizeof(result.code)-1);
        result.offset = offset; result.factor = factor; result.noise = noise; result.saved = saved;
        cache[cacheSlot] = result; cacheSlot = (cacheSlot + 1) % 4;
        if (cachedCount < 4) ++cachedCount;
        if (reply) reply(result);
    }
    void reject(const RpPacket &p,const char *code) { emit(p,code,false); }
    void complete(const char *code,bool saved) {
        busy = false;
        emit(request,code,saved);
    }
    void finish() {
        std::sort(acquisition,acquisition+ACQUIRE_SAMPLES);
        int64_t sum = 0;
        for (unsigned i = 3; i < ACQUIRE_SAMPLES-3; ++i) sum += acquisition[i];
        double average = static_cast<double>(sum)/(ACQUIRE_SAMPLES-6);
        double spread = static_cast<double>(acquisition[ACQUIRE_SAMPLES-4])-acquisition[3];
        double allowedSpread=fmax(1000.0,5.0*noise);
        if (!strcmp(request.op,"READ") && calibrated && noise>0)
            allowedSpread=fmax(20.0,fmax(3.0*noise,5.0*fabs(factor)));
        if (spread > allowedSpread) { complete("NOISY",false); return; }
        if (!strcmp(request.op,"READ")) {
            RpPacket result=measurement(lastAdcMs,++measurementSequence);
            result.session=request.session; result.id=request.id;
            result.raw=(int32_t)llround(average);
            result.grams=calibrated ? (average-offset)/factor : 0;
            if (calibrated && fabs(result.grams)>1e9) result.sensor=RP_SATURATED;
            busy=false;
            cache[cacheSlot]=result; cacheSlot=(cacheSlot+1)%4;
            if (cachedCount<4) ++cachedCount;
            if (reply) reply(result);
            return;
        }
        if (!strcmp(request.op,"TARE")) {
            offset = average; noise = spread; tared = true;
            calibrated=isfinite(factor) && fabs(factor)>1e-9;
        } else {
            double signal = average - offset;
            double measuredNoise = fmax(1.0,fmax(spread,noise));
            double candidate = signal / request.mass;
            if (fabs(signal) < fmax(20.0,5.0*measuredNoise) ||
                !isfinite(candidate) || fabs(candidate) <= 1e-9) {
                complete("NOISY",false); return;
            }
            factor = candidate; noise = measuredNoise; calibrated = true;
        }
        placed = false; confirmations = pendingEvent = 0;
        // A tare before the first calibration is deliberately RAM-only.
        bool saved = calibrated && persist();
        complete(calibrated && !saved ? "PERSIST_FAILED" : "OK",saved);
    }
};
}
