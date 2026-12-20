// Host test, no ESP-IDF, network or audio hardware required.
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "indicator.h"

static void check_animation(light_t state)
{
    ring_frame_t first, frame;
    ring_render(state, 0, first);
    bool moved = false;
    for (unsigned ms = 0; ms <= 8000; ms++) {
        ring_render(state, ms, frame);
        moved |= memcmp(first, frame, sizeof(first)) != 0;
        for (unsigned i = 0; i < RING_LEDS; i++) {
            unsigned power = 0;
            for (unsigned ch = 0; ch < 3; ch++) {
                assert(frame[i][ch] <= RING_MAX);
                power += frame[i][ch];
            }
            assert(power > 0 && power <= 64);
        }
    }
    assert(moved);
}

static void check_comet(light_t state, unsigned step, bool reverse)
{
    ring_frame_t frame;
    for (unsigned tick = 0; tick < 2 * RING_LEDS; tick++) {
        ring_render(state, tick * step, frame);
        unsigned tip = reverse ? RING_LEDS - 1 - tick % RING_LEDS : tick % RING_LEDS;
        for (unsigned i = 0; i < RING_LEDS; i++) {
            assert(i == tip || frame[tip][2] > frame[i][2]);
        }
    }
}

int main(void)
{
    assert(RING_LEDS == 7 && RING_MAX == 24);
    for (int i = CONNECTING; i <= REPLY_FAILED; i++) {
        check_animation(i);
    }
    check_comet(SETUP_AP, 240, false);
    check_comet(THINKING, 160, true);
    ring_frame_t a, b;
    ring_render(INTERRUPTED, 0, a);
    assert(a[0][0] > a[0][1] && a[0][2] > a[0][1]);
    ring_render(INTERRUPTED, 320, a);
    ring_render(LISTENING, 0, b);
    assert(!memcmp(a, b, sizeof(a)));
    ring_render(REPLY_FAILED, 200, a);
    assert(!a[0][0] && a[0][1] > 0 && !a[0][2]); // GRB
    ring_render(REPLY_FAILED, 2400, a);
    ring_render(READY, 0, b);
    assert(!memcmp(a, b, sizeof(a)));
    ring_render(OFFLINE, 2400, a);
    assert(memcmp(a, b, sizeof(a)));
    ring_render(OFFLINE, 800, b);
    assert(!memcmp(a, b, sizeof(a))); // stays offline until another event
    puts("ring tests passed");
}
