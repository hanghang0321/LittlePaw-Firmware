#pragma once

#include <stdint.h>

typedef enum {
    CONNECTING, SETUP_AP, READY, LISTENING, THINKING, PLAYING,
    INTERRUPTED, OFFLINE, REPLY_FAILED,
} light_t;

enum { RING_LEDS = 7, RING_MAX = 24 };
typedef uint8_t ring_frame_t[RING_LEDS][3]; // WS2812 wire order: G, R, B

void indicator_start(void);
void indicator_set(light_t state);
void ring_render(light_t state, uint32_t elapsed_ms, ring_frame_t pixels);
