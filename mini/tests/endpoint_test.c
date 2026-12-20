// Host-side regression tests for the gate following VADNet. Use sdkconfig.defaults.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "endpoint.h"

int main(void)
{
    endpoint_t e = {0};
    for (int i = 0; i < 100; ++i) {
        assert(endpoint_step(&e, 512, false, -52, false) == QUIET);
    }
    float room = e.noise_db;
    // Playback alone, low residual speech and an isolated loud transient.
    for (int i = 0; i < 30; ++i) {
        assert(endpoint_step(&e, 512, false, -20, true) == QUIET);
        assert(endpoint_step(&e, 512, true, -50, true) == QUIET);
        assert(endpoint_step(&e, 512, true, -20, true) == QUIET);
    }
    assert(e.noise_db == room);
    assert(endpoint_step(&e, 512, true, NAN, true) == QUIET);
    // Sustained near-end speech interrupts playback. A pause must not end the turn.
    assert(endpoint_step(&e, 512, true, -24, true) == QUIET);
    assert(endpoint_step(&e, 512, true, -26, true) == QUIET);
    assert(endpoint_step(&e, 512, true, -23, true) == BEGIN_TURN);
    for (int i = 0; i < 12; ++i) {
        assert(endpoint_step(&e, 512, false, -70, false) == CONTINUE_TURN);
    }
    assert(endpoint_step(&e, 512, true, -48, false) == CONTINUE_TURN);
    for (int i = 0; i < 12; ++i) {
        assert(endpoint_step(&e, 512, false, -70, false) == CONTINUE_TURN);
    }
    assert(endpoint_step(&e, 512, false, -70, false) == END_TURN);
    // Variable frame size, maximum utterance, then require silence before rearming.
    assert(endpoint_step(&e, 256, true, -34, false) == QUIET);
    assert(endpoint_step(&e, 256, true, -34, false) == BEGIN_TURN);
    for (int i = 1; i < 28 * 16000 / 256; ++i) {
        assert(endpoint_step(&e, 256, true, -34, false) == CONTINUE_TURN);
    }
    assert(endpoint_step(&e, 256, true, -34, false) == END_TURN);
    assert(endpoint_step(&e, 512, true, -34, false) == QUIET);
    assert(endpoint_step(&e, 512, false, -70, false) == QUIET);
    assert(endpoint_step(&e, 512, true, -34, false) == BEGIN_TURN);
    puts("endpoint tests passed");
}
