/* SPDX-License-Identifier: GPL-3.0-or-later */
/* UDP between the reader (reader/deck_most.c) and the front end, on 127.0.0.1 only. The structs go out as they are
 * in memory; a packet with the wrong size or magic is ignored. */
#ifndef F36DECK_FRAME_H
#define F36DECK_FRAME_H

#include <stdint.h>
#include "../gen/deck_signals.h"

enum {
    DECK_PLUGIN_PORT = 42897,      /* the front end listens here for deck_frame */
    DECK_WORKER_PORT = 42898,      /* the reader listens here for deck_want */
    DECK_FRAME_MAGIC = 0x46333652, /* "F36R" */
    DECK_WANT_MAGIC = 0x46333657   /* "F36W" */
};

enum {                        /* deck_frame.link */
       DECK_LINK_OPENING = 0, /* MOST tunnel not open yet */
       DECK_LINK_UP = 1,
       DECK_LINK_FAILED = 2 /* the link was lost; the reader ends and is started again */
};

enum { DECK_CODES_NONE = -1, DECK_CODES_BUSY = -2, DECK_CODES_FAILED = -3 };

struct deck_frame {
    uint32_t magic, seq;
    uint64_t sent_ms; /* CLOCK_MONOTONIC, shared by processes on one QNX node */
    uint32_t link;
    uint32_t wanted; /* deck_want.signals being read; the front end resends its want if this differs */
    uint32_t valid;  /* bit per DECK_S_*: value[] holds a reading taken at sampled_ms[] */
    uint32_t reserved;
    double
        value[DECK_SIGNAL_COUNT]; /* display units: °C, bar, rpm, kW, Nm, %, °, °/s, g, L/h, L/100km, L, km, km/h, V */
    uint64_t sampled_ms[DECK_SIGNAL_COUNT];
    int32_t codes;         /* DECK_CODES_* or how many codes the last read found */
    uint32_t codes_serial; /* the deck_want.codes_serial this answers */
    uint8_t code[2][3];    /* first two DTCs (3 bytes each) */
    uint8_t code_status[2];
};

struct deck_want {
    uint32_t magic;
    uint32_t signals;      /* bit per DECK_S_*: what the visible page shows; 0 = read nothing */
    uint32_t codes_serial; /* bump to ask for one fault-code read */
};

#endif
