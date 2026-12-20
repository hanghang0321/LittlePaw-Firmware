#include "endpoint.h"

#include <math.h>
#include "sdkconfig.h"

endpoint_event_t endpoint_step(endpoint_t *e, unsigned samples, bool speech, float db, bool playback)
{
    if (e->noise_db == 0) {
        e->noise_db = -65;
    }
    if (!e->active) {
        if (!speech) {
            e->speech = 0;
            e->wait_quiet = false;
            // Never learn the loudspeaker as background noise.
            if (!playback && isfinite(db)) {
                e->noise_db += 0.04f * (fmaxf(-85, fminf(db, -38)) - e->noise_db);
            }
            return QUIET;
        }
        // VADNet already requires 64 ms. During playback require multiple
        // consecutive frames above both the room floor and residual echo floor.
        float floor = playback ? CONFIG_PICO_BARGE_DB : CONFIG_PICO_VAD_DB;
        float threshold = fmaxf(floor, fminf(-35, e->noise_db + (playback ? 9 : 5)));
        if (e->wait_quiet || !isfinite(db) || db < threshold) {
            e->speech = 0;
            return QUIET;
        }
        e->speech += samples;
        if (e->speech < 16 * (playback ? CONFIG_PICO_BARGE_MS : 32)) {
            return QUIET;
        }
        e->active = true;
        e->length = e->silence = 0;
        return BEGIN_TURN;
    }
    e->length += samples;
    e->silence = speech ? 0 : e->silence + samples;
    // Include VADNet's 96 ms release time. Bound utterances below the 30 s
    // protocol limit, including the prefix and the last frame.
    if (e->silence >= 16 * (CONFIG_PICO_END_MS - 96) || e->length >= 28 * 16000) {
        e->active = false;
        e->wait_quiet = speech;
        e->speech = 0;
        return END_TURN;
    }
    return CONTINUE_TURN;
}
