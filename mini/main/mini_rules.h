#pragma once
#include <stdbool.h>
#include <stdint.h>

// Both charger outputs are active-low open drains. These values are the observed pin levels.
static inline const char *charge_label(unsigned stat)
{
    static const char *const states[4] = {
        "latched_fault", "recoverable_fault", "charge_state", "idle_disabled_or_done"
    };
    return states[stat & 3u];
}
typedef struct { int sys_mv, vbus_mv; unsigned stat; bool valid; } mini_sample_t;
typedef struct { bool low; uint32_t began; } low_timer_t;
static inline bool usb_supply(const mini_sample_t *v)
{
    return v->valid && v->vbus_mv >= 4000;
}
static inline bool under_voltage(const mini_sample_t *v)
{
    return v->valid && !usb_supply(v) && v->sys_mv < 3250;
}
static inline bool low_for_six_seconds(low_timer_t *timer, const mini_sample_t *v, uint32_t now)
{
    if (!under_voltage(v)) { timer->low=false; return false; }
    if (!timer->low) { timer->low=true; timer->began=now; return false; }
    return (uint32_t)(now-timer->began)>=6000u;
}
// Production application only. The independent fixture uses a different key gesture.
typedef enum { MINI_IDLE, MINI_HELD, MINI_RELEASING } mini_key_state_t;
typedef enum { MINI_KEEP, MINI_SLEEP, MINI_SETUP } mini_action_t;
typedef struct {
    mini_key_state_t state;
    bool armed;
    uint32_t started, released, duration;
} mini_key_t;
static inline mini_action_t key_action(mini_key_t *k, bool down, uint32_t now)
{
    if (!k->armed) {
        if (down) k->released=now;
        else if ((uint32_t)(now-k->released)>=400) k->armed=true;
        return MINI_KEEP;
    }
    if (k->state==MINI_IDLE && down) {
        k->state=MINI_HELD; k->started=now; k->duration=0;
    }
    if (k->state==MINI_HELD) {
        k->duration=now-k->started;
        if (!down) { k->state=MINI_RELEASING; k->released=now; }
    } else if (k->state==MINI_RELEASING) {
        if (down) k->state=MINI_HELD;
        else if ((uint32_t)(now-k->released)>=80) {
            uint32_t d=k->duration;
            k->state=MINI_IDLE; k->duration=0;
            return d>=6000 ? MINI_SETUP : d>=2500 ? MINI_SLEEP : MINI_KEEP;
        }
    }
    return MINI_KEEP;
}
