// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdio.h>
#include "mini_rules.h"

static mini_action_t gesture(uint32_t began, uint32_t duration) {
    mini_key_t k = {.released=began-500};
    assert(key_action(&k, false, began-10) == MINI_KEEP);
    assert(key_action(&k, true, began) == MINI_KEEP);
    assert(key_action(&k, false, began+duration) == MINI_KEEP);
    assert(key_action(&k, false, began+duration+79) == MINI_KEEP);
    return key_action(&k, false, began+duration+80);
}

int main(void) {
    assert(gesture(1000,2499) == MINI_KEEP);
    assert(gesture(1000,2500) == MINI_SLEEP);
    assert(gesture(1000,5999) == MINI_SLEEP);
    assert(gesture(1000,6000) == MINI_SETUP);
    assert(gesture(UINT32_MAX-10,6400) == MINI_SETUP);
    mini_key_t k={0};
    assert(key_action(&k,true,1000)==MINI_KEEP);
    assert(key_action(&k,true,9500)==MINI_KEEP);
    assert(key_action(&k,false,9900)==MINI_KEEP);
    assert(key_action(&k,false,10300)==MINI_KEEP);
    low_timer_t timer={0};
    mini_sample_t v={.sys_mv=3249,.vbus_mv=3000,.valid=true};
    assert(!low_for_six_seconds(&timer,&v,100));
    assert(!low_for_six_seconds(&timer,&v,6099));
    assert(low_for_six_seconds(&timer,&v,6100));
    v.vbus_mv=4000;
    assert(!low_for_six_seconds(&timer,&v,6101));
    v.vbus_mv=3999;
    assert(!low_for_six_seconds(&timer,&v,7090));
    v.valid=false;
    assert(!low_for_six_seconds(&timer,&v,15000));
    v.valid=true;
    v.sys_mv=3250;
    assert(!under_voltage(&v));
    puts("mini power and key rules passed");
    return 0;
}
