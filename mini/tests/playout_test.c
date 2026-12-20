// Pure host tests; no board, credentials, network or IDF libraries.
#include <assert.h>
#include <stdio.h>
#include "playout.h"

int main(void)
{
    playout_t p = {0};
    int16_t pcm[320] = {0};
    assert(playout_cold(&p, 14));
    assert(!playout_ready(false, 7 * 320 + 319, 100, false));
    assert(playout_ready(false, 8 * 320, 60, false));
    assert(!playout_ready(false, 1, 139, false));
    assert(playout_ready(false, 1, 140, false));
    // A short final packet cannot hang waiting for the target.
    assert(playout_ready(false, 11, 0, true));
    assert(playout_ready(true, 11, 0, true));
    playout_resume(&p, 160, 60);
    playout_written(&p, pcm, 320, 180);
    assert(p.samples == 320 && p.startup_ms == 60 && p.stalls == 0);
    assert(!playout_cold(&p, 200));
    assert(playout_cold(&p, 201));
    assert(!playout_ready(true, 10 * 320, 189, false));
    assert(playout_ready(true, 10 * 320, 190, false));
    assert(playout_ready(true, 11 * 320, 80, false));
    playout_resume(&p, 350, 80);
    assert(p.stalls == 1 && p.worst_stall == 150 && p.stalled_ms == 150);
    pcm[8] = -32768;
    playout_written(&p, pcm, 13, 353);
    assert(p.longest_soft == 328 && p.soft_run == 4 && p.samples == 333);
    // Clock wrap should neither report false starvation nor block new speech.
    p.last_write = UINT32_MAX - 10;
    assert(!playout_cold(&p, 9));
    assert(playout_cold(&p, 10));
    playout_resume(&p, 10, 0);
    assert(p.stalls == 2 && p.stalled_ms == 151 && p.worst_stall == 150);
    puts("playout tests passed");
}
