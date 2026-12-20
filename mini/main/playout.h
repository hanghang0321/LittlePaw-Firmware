#pragma once

#include <stdbool.h>
#include <stdint.h>

// All clock values are monotonic milliseconds; PCM is always mono 16 kHz.
// Packet lengths vary at synthesis boundaries. Buffer samples, not packets.
enum { PLAYOUT_PER_MS = 16, PLAYOUT_DMA_MS = 20 };

typedef struct {
    uint32_t samples;
    uint32_t last_write;
    uint32_t startup_ms;
    uint32_t stalls;
    uint32_t stalled_ms;
    uint32_t worst_stall;
    uint32_t soft_run;
    uint32_t longest_soft;
} playout_t;

static inline bool playout_cold(const playout_t *p, uint32_t now)
{
    // Four 5 ms I2S descriptors can cover a small scheduling gap.
    return !p->samples || now - p->last_write > PLAYOUT_DMA_MS;
}

static inline bool playout_ready(bool refill, uint32_t ahead, uint32_t waited, bool flush)
{
    // The legacy server bursts ~100 ms, so typical startup costs ~60 ms.
    // A short utterance or a full packet queue must always drain immediately.
    return flush || ahead >= (refill ? 220 : 160) * PLAYOUT_PER_MS ||
           waited >= (refill ? 190 : 140);
}

static inline void playout_resume(playout_t *p, uint32_t now, uint32_t waited)
{
    if (!p->samples) {
        p->startup_ms = waited;
    } else if (now - p->last_write > PLAYOUT_DMA_MS) {
        uint32_t gap = now - p->last_write - PLAYOUT_DMA_MS;
        p->stalls++;
        p->stalled_ms += gap;
        if (gap > p->worst_stall) {
            p->worst_stall = gap;
        }
    }
}

static inline void playout_written(playout_t *p, const int16_t *pcm, uint32_t count, uint32_t now)
{
    // Track quiet source audio separately from an empty network queue.
    // No microphone data is used or retained.
    for (uint32_t i = 0; i < count; i++) {
        if (pcm[i] <= -128 || pcm[i] >= 128) {
            p->soft_run = 0;
        } else if (++p->soft_run > p->longest_soft) {
            p->longest_soft = p->soft_run;
        }
    }
    p->last_write = now;
    p->samples += count;
}
