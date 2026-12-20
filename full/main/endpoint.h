#pragma once

#include <stdbool.h>
#include <stdint.h>

// Times are measured in 16 kHz samples, independent of AFE frame size.
typedef struct {
    unsigned speech, silence, length;
    float noise_db;
    bool active, wait_quiet;
} endpoint_t;

typedef enum { QUIET, BEGIN_TURN, CONTINUE_TURN, END_TURN } endpoint_event_t;

endpoint_event_t endpoint_step(endpoint_t *e, unsigned samples, bool speech, float db, bool playback);
