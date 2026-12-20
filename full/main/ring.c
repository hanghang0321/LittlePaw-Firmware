#include "indicator.h"

// The renderer is pure integer arithmetic. No timers, playback buffers or
// microphone samples are involved. Brightness is always bounded per channel.
static unsigned breathe(uint32_t ms, unsigned period)
{
    unsigned t = ms % period;
    if (t > period / 2) {
        t = period - t;
    }
    unsigned x = t * 512 / period;
    return x * x * (768 - 2 * x) >> 16; // smoothstep, 0..256
}

// One bright leading pixel with a three-pixel fading tail. Interpolate
// between adjacent positions so the head glides even on a seven-pixel ring.
static unsigned comet(unsigned pixel, uint32_t ms, unsigned step)
{
    static const uint16_t tail[RING_LEDS] = {256, 128, 56, 16};
    unsigned d = (ms / step + RING_LEDS - pixel) % RING_LEDS;
    unsigned f = ms % step;
    return (tail[d] * (step - f) + tail[(d + 1) % RING_LEDS] * f) / step;
}

static void color(uint8_t pixel[3], unsigned r, unsigned g, unsigned b)
{
    pixel[0] = g > RING_MAX ? RING_MAX : g;
    pixel[1] = r > RING_MAX ? RING_MAX : r;
    pixel[2] = b > RING_MAX ? RING_MAX : b;
}

void ring_render(light_t state, uint32_t ms, ring_frame_t pixels)
{
    // Brief cues expire locally. A new connection or turn always preempts
    // the animation immediately without a timer writing stale state back.
    if (state == INTERRUPTED && ms >= 320) {
        state = LISTENING;
        ms -= 320;
    } else if (state == REPLY_FAILED && ms >= 2400) {
        state = READY;
        ms -= 2400;
    }
    for (unsigned i = 0; i < RING_LEDS; i++) {
        unsigned level;
        unsigned mirror = i <= RING_LEDS / 2 ? i : RING_LEDS - i;
        switch (state) {
        case SETUP_AP: // Blue comet with a little cyan at its tip.
            level = comet(i, ms, 240);
            color(pixels[i], 0, 1 + level / 24, 4 + level / 13);
            break;
        case CONNECTING: // Two amber fireflies.
            level = comet(i, ms, 180) + comet((i + 3) % RING_LEDS, ms, 180) / 2;
            color(pixels[i], 3 + level / 16, 1 + level / 32, 0);
            break;
        case READY:
            level = breathe(ms, 4000);
            color(pixels[i], 0, 3 + level / 52, 1 + level / 128);
            break;
        case LISTENING: // Ripples converge from both sides of the ring.
            level = breathe(ms + 160 * mirror, 1280);
            color(pixels[i], 0, 8 + level / 16, 5 + level / 22);
            break;
        case THINKING:
            level = comet(RING_LEDS - 1 - i, ms, 160);
            color(pixels[i], 3 + level / 18, 1 + level / 48, 5 + level / 14);
            break;
        case PLAYING: // Two travelling waves, rose and peach.
            level = breathe(ms + 240 * i, 840);
            color(pixels[i], 9 + level / 18, 2 + level / 30, 11 - level / 32);
            break;
        case INTERRUPTED:
            level = 256 - ms * 256 / 320;
            color(pixels[i], level / 15, 8 + level / 16, 6 + level / 16);
            break;
        case OFFLINE: // Alternate two sides, distinct from connection attempts.
            level = breathe(ms + (i < 3 ? 0 : 800), 1600);
            color(pixels[i], 4 + level / 16, 1 + level / 64, 0);
            break;
        case REPLY_FAILED:
            level = ms % 1200 < 800 ? breathe(ms, 400) : 0;
            color(pixels[i], 4 + level / 14, 0, 0);
            break;
        default:
            color(pixels[i], 0, 0, 0);
        }
    }
}
