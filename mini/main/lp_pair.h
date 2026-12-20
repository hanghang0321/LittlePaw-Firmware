// SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>

// The requester must be physically connected to the chip's USB CDC port.
// The code belongs only to the current AP session, never to the account.
#define LP_CODE_LEN 12
#define LP_REQUEST "LP-PAIR?"
#define LP_NAME_MAX 32
typedef struct {
    unsigned pos;
    bool ignore;
} lp_reader_t;

static inline bool lp_receive(lp_reader_t *r, char c)
{
    if (c == '\r' || c == '\n') {
        bool complete = !r->ignore && r->pos == sizeof(LP_REQUEST) - 1;
        r->pos = 0; r->ignore = false;
        return complete;
    }
    if (!r->ignore && r->pos < sizeof(LP_REQUEST) - 1 && c == LP_REQUEST[r->pos]) ++r->pos;
    else r->ignore = true;
    return false;
}

static inline void lp_code(const uint8_t random_bytes[LP_CODE_LEN], char output[LP_CODE_LEN + 1])
{
    static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    _Static_assert(sizeof(alphabet) == 33, "32 unambiguous symbols");
    for (size_t i = 0; i < LP_CODE_LEN; ++i) output[i] = alphabet[random_bytes[i] & 31U];
    output[LP_CODE_LEN] = 0;
}

static inline void lp_identity(char id[49], const uint8_t *bytes)
{
    static const char digits[] = "0123456789abcdef";
    memcpy(id, "lp-", 3);
    for (unsigned i = 0; i < 12; ++i) {
        id[i*2+3] = digits[bytes[i] >> 4];
        id[i*2+4] = digits[bytes[i] & 15];
    }
    id[27] = 0;
}

static inline bool lp_identity_valid(const char *id)
{
    return !memcmp(id, "lp-", 3) && id[27] == 0 && strspn(id+3, "0123456789abcdef") == 24;
}

