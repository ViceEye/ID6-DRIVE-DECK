/* SPDX-License-Identifier: GPL-3.0-or-later
 * deck-most: reads the signals the front end's page shows over the head unit's MOST diagnostic tunnel and sends them
 * to the front end (src/app/wire/deck_frame.h).
 *
 * Read only: UDS 22, OBD mode 01 and UDS 19 02 (fault codes, on request); request() refuses anything else and the VIN.
 * MOST only: the HSFZ gateway is never used. Nothing is read while nothing is shown.
 * Request ids and scaling are for an F36 420i (B48, 8-speed automatic); other cars may differ.
 * Tunnel, lease and reconnect: the ID6 apps' diag_link / most_link (MIT, ID6 Apps contributors).
 * Ends when its parent (the plugin's process) goes away. Never writes a core dump.
 */
#define _POSIX_C_SOURCE 200809L
#include "deck_frame.h"
#include "diag_link.h"
#include "diagnostic_lease.h"
#include "gauge_core.h"
#include "gauge_coexistence.h"
#include "most/most_link.h"

#include <errno.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

enum { DME = 0x12, ICM = 0x1c, EGS = 0x18, EPS = 0x30, FEM = 0x40, KOMBI = 0x60, TANK_LITRES = 60 /* F36 420i */ };
enum {
    REQUEST_MS = 600,
    CODES_MS = 1800,
    LEASE_WAIT_MS = 300,
    LEASE_POLL_MS = 20,
    SEND_MS = 100,
    FAST_MS = 150,     /* period of needle values */
    BEAT_MS = 1000,    /* a frame at least this often, even with nothing new */
    RETRY_MS = 2000,   /* after no reply: the lease is held by another app, or the tunnel refused once */
    SILENT_MS = 20000, /* after no reply three times in a row */
    REFUSED_MS = 60000 /* after a negative response */
};
#define FUEL_G_PER_L 745.0

enum {
    NO_FF = 1, /* all bytes FF means no value (e.g. engine off) */
    SIGNED = 2,
    CONFIRM = 4, /* a jump of over 25 degrees counts once the next reading agrees */
    FLOAT = 8,   /* 4-byte big-endian IEEE float */
    VALID = 16   /* a 2-byte validity code follows the value; only 1 and 2 mean valid */
};
struct item {
    unsigned char ecu, sid;
    unsigned short id;
    unsigned char n, skip, flags;
    unsigned period_ms;
    double scale, offset, lo, hi;
};
enum {
    I_AMB,
    I_MAP,
    I_COOLD,
    I_COOLP,
    I_OILT,
    I_IATD,
    I_IATP,
    I_RPM,
    I_SPEED,
    I_LOAD,
    I_PEDAL,
    I_IGND,
    I_IGNP,
    I_OILP,
    I_RAILD,
    I_RAILP,
    I_LAMBDA,
    I_STFT,
    I_LTFT,
    I_FUELG,
    I_FUEL,
    I_VOLT,
    I_TQA,
    I_TQR,
    I_ATF,
    I_PEDE,
    I_AVGC,
    I_RANGE,
    I_TANKK,
    I_YAW,
    I_GLAT,
    I_GLONG,
    I_PINION,
    I_FGEAR,
    I_SELM,
    I_COUNT
};
#define PCT (100.0 / 255)
#define TRIM (100.0 / 128)
/* clang-format off */
static const struct item items[I_COUNT] = {
    /*            unit sid   id      n  skip flags            period   scale        offset   lowest highest */
    [I_AMB]    = {DME, 0x22, 0x4201, 2, 0, NO_FF,           5000,    1 / 256.0,   0,       40,    115},     /* kPa */
    [I_MAP]    = {DME, 0x22, 0x4205, 2, 0, NO_FF,           FAST_MS, 1 / 128.0,   0,       20,    450},     /* kPa absolute */
    [I_COOLD]  = {DME, 0x22, 0x4300, 2, 0, NO_FF | CONFIRM, 3000,    0.1,         -273.15, -48,   150},
    [I_COOLP]  = {DME, 0x01, 0x05,   1, 0, NO_FF | CONFIRM, 3000,    1,           -40,     -40,   150},
    [I_OILT]   = {DME, 0x01, 0x5c,   1, 0, NO_FF | CONFIRM, 3000,    1,           -40,     -40,   170},
    [I_IATD]   = {DME, 0x22, 0x580f, 1, 0, NO_FF,           2000,    0.75,        -48,     -48,   143.25},
    [I_IATP]   = {DME, 0x01, 0x0f,   1, 0, NO_FF,           2000,    1,           -40,     -40,   143},
    [I_RPM]    = {DME, 0x01, 0x0c,   2, 0, NO_FF,           FAST_MS, 0.25,        0,       0,     9000},
    [I_SPEED]  = {DME, 0x01, 0x0d,   1, 0, NO_FF,           FAST_MS, 1,           0,       0,     254},     /* km/h */
    [I_LOAD]   = {DME, 0x01, 0x04,   1, 0, 0,               FAST_MS, PCT,         0,       0,     100.01},  /* FF is 100 % */
    [I_PEDAL]  = {DME, 0x01, 0x49,   1, 0, 0,               FAST_MS, PCT,         0,       0,     100.01},
    [I_IGND]   = {DME, 0x22, 0x4a49, 2, 0, NO_FF | SIGNED,  FAST_MS, 0.1,         0,       -64,   64},
    [I_IGNP]   = {DME, 0x01, 0x0e,   1, 0, 0,               FAST_MS, 0.5,         -64,     -64,   63.5},
    [I_OILP]   = {DME, 0x22, 0x586f, 2, 0, NO_FF,           1000,    1 / 1000.0,  0,       0,     20},      /* bar */
    [I_RAILD]  = {DME, 0x22, 0x56d7, 2, 0, NO_FF,           1000,    1 / 50.0,    0,       0,     500},     /* bar */
    [I_RAILP]  = {DME, 0x01, 0x23,   2, 0, NO_FF,           1000,    0.1,         0,       0,     500},
    [I_LAMBDA] = {DME, 0x22, 0x5889, 2, 0, NO_FF,           FAST_MS, 16 / 65535.0, 0,      0.5,   2},
    [I_STFT]   = {DME, 0x01, 0x06,   1, 0, NO_FF,           1000,    TRIM,        -100,    -100,  100},
    [I_LTFT]   = {DME, 0x01, 0x07,   1, 0, NO_FF,           5000,    TRIM,        -100,    -100,  100},
    [I_FUELG]  = {DME, 0x01, 0x9d,   2, 0, NO_FF,           1000,    0.02,        0,       0,     100},     /* g/s */
    [I_FUEL]   = {DME, 0x01, 0x2f,   1, 0, 0,               10000,   PCT,         0,       0,     100.01},  /* % of the tank */
    [I_VOLT]   = {DME, 0x01, 0x42,   2, 0, NO_FF,           3000,    0.001,       0,       6,     18},
    [I_TQA]    = {DME, 0x01, 0x62,   1, 0, 0,               FAST_MS, 1,           -125,    -125,  130},     /* % of I_TQR */
    [I_TQR]    = {DME, 0x01, 0x63,   2, 0, NO_FF,           60000,   1,           0,       1,     2000},    /* Nm */
    [I_ATF]    = {EGS, 0x22, 0xda12, 2, 0, NO_FF | CONFIRM, 10000,   1,           -48,     -48,   180},
    /* EGS's pedal is already 0-100 %; KOMBI's values are those the instrument cluster shows. */
    [I_PEDE]   = {EGS, 0x22, 0xda2c, 2, 0, NO_FF | SIGNED,  FAST_MS, 1,           0,       -5,    105},     /* % */
    [I_AVGC]   = {KOMBI, 0x22, 0xd126, 2, 0, NO_FF,         5000,    0.01,        0,       0,     99},      /* L/100km */
    [I_RANGE]  = {KOMBI, 0x22, 0xd126, 2, 6, NO_FF,         5000,    0.1,         0,       0,     2000},    /* km; same reply as I_AVGC */
    [I_TANKK]  = {KOMBI, 0x22, 0xd11f, 2, 6, NO_FF,         10000,   1 / 128.0,   0,       0,     100},     /* L */
    [I_YAW]    = {ICM, 0x22, 0xdbd9, 4, 0, FLOAT | VALID,   FAST_MS, 1,           0,       -150,  150},     /* deg/s */
    [I_GLAT]   = {ICM, 0x22, 0xdbda, 4, 0, FLOAT | VALID,   FAST_MS, 1 / 9.80665, 0,       -3,    3},       /* m/s2 -> g */
    [I_GLONG]  = {ICM, 0x22, 0xdbdb, 4, 0, FLOAT | VALID,   FAST_MS, 1 / 9.80665, 0,       -3,    3},
    [I_PINION] = {EPS, 0x22, 0xdb57, 4, 0, NO_FF | SIGNED,  FAST_MS, 0.01,        0,       -900,  900},     /* deg */
    [I_FGEAR]  = {FEM, 0x22, 0xdabc, 1, 0, NO_FF,           FAST_MS, 1,           0,       1,     13},      /* 1 N, 2 R, 3 P, 5.. 1st.. */
    [I_SELM]   = {EGS, 0x22, 0xda27, 1, 3, 0,               FAST_MS, 1,           0,       0,     255},     /* 6: lever in M/S */
};
/* clang-format on */

/* Items each signal needs; alt is asked while main gives nothing. */
struct need {
    signed char main, alt, also, also2;
};
#define NONE -1
static const struct need needs[DECK_SIGNAL_COUNT] = {
    [DECK_S_oilT] = {I_OILT, NONE, NONE, NONE},     [DECK_S_coolant] = {I_COOLD, I_COOLP, NONE, NONE},
    [DECK_S_iat] = {I_IATD, I_IATP, NONE, NONE},    [DECK_S_boost] = {I_MAP, NONE, I_AMB, NONE},
    [DECK_S_rpm] = {I_RPM, NONE, NONE, NONE},       [DECK_S_power] = {I_TQA, NONE, I_TQR, I_RPM},
    [DECK_S_torque] = {I_TQA, NONE, I_TQR, NONE},   [DECK_S_load] = {I_LOAD, NONE, NONE, NONE},
    [DECK_S_pedal] = {I_PEDE, I_PEDAL, NONE, NONE}, [DECK_S_timing] = {I_IGND, I_IGNP, NONE, NONE},
    [DECK_S_oilP] = {I_OILP, NONE, NONE, NONE},     [DECK_S_rail] = {I_RAILD, I_RAILP, NONE, NONE},
    [DECK_S_lambda] = {I_LAMBDA, NONE, NONE, NONE}, [DECK_S_stft] = {I_STFT, NONE, NONE, NONE},
    [DECK_S_ltft] = {I_LTFT, NONE, NONE, NONE},     [DECK_S_frate] = {I_FUELG, NONE, NONE, NONE},
    [DECK_S_avgCons] = {I_AVGC, NONE, NONE, NONE},  [DECK_S_range] = {I_RANGE, NONE, NONE, NONE},
    [DECK_S_fuelL] = {I_TANKK, I_FUEL, NONE, NONE}, [DECK_S_speed] = {I_SPEED, NONE, NONE, NONE},
    [DECK_S_volt] = {I_VOLT, NONE, NONE, NONE},     [DECK_S_steer] = {I_PINION, NONE, NONE, NONE},
    [DECK_S_yaw] = {I_YAW, NONE, NONE, NONE},       [DECK_S_gLong] = {I_GLONG, NONE, NONE, NONE},
    [DECK_S_gLat] = {I_GLAT, NONE, NONE, NONE},     [DECK_S_gear] = {I_FGEAR, NONE, NONE, NONE},
    [DECK_S_transT] = {I_ATF, NONE, NONE, NONE},
};

static struct {
    int ok, gone; /* gone: refused or silent, alt stands in */
    unsigned fails;
    double value, pending;
    int have_pending;
    uint64_t at, due;
} st[I_COUNT];
static struct deck_frame frame;
static struct deck_want want = {DECK_WANT_MAGIC, 0, 0};
static double pedal_zero = 36 * PCT; /* P49 with the foot off (about 14 %); lowered when less is read */
static int trace = 0, dirty = 0;

static void fatal(int sig) {
    (void)sig;
    _exit(3);
}

/* Returns the positive reply's length (prefix included), -1 link lost, -2 refused (NRC in *negative),
 * -3 no reply or not allowed. */
static int request(struct diag_link* link, unsigned ecu, const unsigned char* uds, unsigned n, unsigned char* reply,
                   unsigned cap, unsigned ms, unsigned* negative) {
    int got;
    unsigned char prefix[3] = {(unsigned char)(uds[0] + 0x40), n > 1 ? uds[1] : 0, n > 2 ? uds[2] : 0};
    const unsigned pn = uds[0] == 0x19 ? 2 : n;
    *negative = 0;
    if (!((uds[0] == 0x22 && n == 3 && !(uds[1] == 0xf1 && uds[2] == 0x90)) || (uds[0] == 0x01 && n == 2) ||
          (uds[0] == 0x19 && n == 3 && uds[1] == 0x02)))
        return -3;
    if (ecu == DME)
        got = diag_link_request(link, ecu, uds, n, prefix, pn, reply, cap, ms, negative);
    else { /* diag_link only serves the DME: take the same lease, then most_link directly */
        const uint64_t until = bd_mono_ms() + LEASE_WAIT_MS;
        size_t len = 0;
        int lock;
        while ((lock = reserve_gateway()) < 0 && errno == EADDRINUSE && diag_running && bd_mono_ms() < until)
            poll(0, 0, LEASE_POLL_MS);
        if (lock < 0)
            got = -3;
        else {
            const enum most_rc rc = most_request_wait((uint8_t)ecu, uds, n, reply, cap, &len, 2000);
            close(lock);
            got = rc == MOST_CLOSED ? -1 : rc != MOST_REPLY ? -3 : (int)len;
            if (got >= 3 && reply[0] == 0x7f) {
                *negative = reply[2];
                got = -2;
            }
            if (got > 0 && ((unsigned)got < pn || memcmp(reply, prefix, pn)))
                got = -3;
        }
    }
    if (trace)
        fprintf(stderr, "req %02X %02X%02X%02X -> %d nrc %02X\n", ecu, uds[0], uds[1], n > 2 ? uds[2] : 0, got,
                *negative);
    return got;
}

static void give_up(unsigned i, unsigned wait_ms) {
    st[i].ok = 0;
    st[i].gone = 1;
    st[i].due = bd_mono_ms() + wait_ms;
}

static void take(unsigned i, const unsigned char* d, unsigned n) {
    const struct item* it = &items[i];
    unsigned raw = 0, ff = 1;
    double v;
    st[i].fails = 0;
    if (n < (unsigned)it->skip + it->n) {
        st[i].ok = 0;
        return;
    }
    for (unsigned k = 0; k < it->n; ++k) {
        raw = raw << 8 | d[it->skip + k];
        ff &= d[it->skip + k] == 0xff;
    }
    if (it->flags & FLOAT) {
        float f;
        uint32_t bits = raw;
        memcpy(&f, &bits, sizeof f);
        v = f;
    } else {
        v = raw;
        if ((it->flags & SIGNED) && (raw & (1u << (8 * it->n - 1))))
            v -= (double)(1ull << (8 * it->n));
    }
    if (it->flags & VALID) {
        const unsigned q =
            n >= (unsigned)it->skip + it->n + 2u ? (unsigned)d[it->skip + it->n] << 8 | d[it->skip + it->n + 1] : 0;
        if (q != 1 && q != 2)
            v = NAN;
    }
    v = v * it->scale + it->offset;
    if (((it->flags & NO_FF) && ff) || !isfinite(v) || v < it->lo || v > it->hi) { /* answered, but no value now */
        st[i].ok = 0;
        st[i].have_pending = 0;
        return;
    }
    if ((it->flags & CONFIRM) && st[i].ok && fabs(v - st[i].value) > 25) {
        if (!st[i].have_pending || fabs(v - st[i].pending) > 25) { /* first time: hold on to the old value */
            st[i].pending = v;
            st[i].have_pending = 1;
            st[i].due = 0; /* and ask again at once */
            return;
        }
    }
    st[i].have_pending = 0;
    st[i].ok = 1;
    st[i].gone = 0;
    st[i].value = v;
    st[i].at = bd_mono_ms();
}

static void put(unsigned s, int ok, double v, uint64_t at) {
    const uint32_t bit = 1u << s;
    if (!ok) {
        if (frame.valid & bit) {
            frame.valid &= ~bit;
            dirty = 1;
        }
        return;
    }
    if (!(frame.valid & bit) || frame.sampled_ms[s] != at)
        dirty = 1;
    frame.valid |= bit;
    frame.value[s] = v;
    frame.sampled_ms[s] = at;
}

static void derive(void) {
    for (unsigned s = 0; s < DECK_SIGNAL_COUNT; ++s) {
        const struct need* q = &needs[s];
        int i = q->main;
        double v;
        if (i < 0)
            continue;
        if (!st[i].ok && q->alt >= 0 && st[(int)q->alt].ok)
            i = q->alt;
        if (!st[i].ok || (q->also >= 0 && !st[(int)q->also].ok) || (q->also2 >= 0 && !st[(int)q->also2].ok)) {
            put(s, 0, 0, 0);
            continue;
        }
        v = st[i].value;
        switch (s) {
        case DECK_S_boost:
            v = (v - st[I_AMB].value) / 100.0;
            break; /* kPa absolute - ambient -> bar */
        case DECK_S_torque:
            v = v / 100.0 * st[I_TQR].value;
            break;
        case DECK_S_power:
            v = v / 100.0 * st[I_TQR].value * st[I_RPM].value / 9549.0;
            if (v < 0)
                v = 0;
            break;
        case DECK_S_frate:
            v = v * 3600.0 / FUEL_G_PER_L;
            break;
        case DECK_S_fuelL:
            if (i == I_FUEL)
                v = v / 100.0 * TANK_LITRES;
            break;
        case DECK_S_gear: /* sent as: 0 P, -1 R, 0.5 N, 1..9 in D, 11..19 in M (DeckApp: GearText) */
            if (v == 3)
                v = 0;
            else if (v == 2)
                v = -1;
            else if (v == 1)
                v = 0.5;
            else if (v >= 5)
                v = v - 4 + (st[I_SELM].ok && st[I_SELM].value == 6 ? 10 : 0);
            else { /* 4: no such code */
                put(s, 0, 0, 0);
                continue;
            }
            break;
        case DECK_S_pedal:
            if (i == I_PEDE) {
                v = v < 0 ? 0 : v > 100 ? 100 : v;
                break;
            }
            if (v >= 8 && v < pedal_zero)
                pedal_zero = v;
            v = v - pedal_zero < 0.6 ? 0 : (v - pedal_zero) / (100 - pedal_zero) * 100;
            break;
        default:
            break;
        }
        put(s, 1, v, st[i].at);
    }
}

static void need_items(unsigned char need[I_COUNT]) {
    memset(need, 0, I_COUNT);
    for (unsigned s = 0; s < DECK_SIGNAL_COUNT; ++s) {
        const struct need* q = &needs[s];
        if (!(want.signals & (1u << s)) || q->main < 0)
            continue;
        need[(int)q->main] = 1;
        if (q->alt >= 0 && st[(int)q->main].due && !st[(int)q->main].ok)
            need[(int)q->alt] = 1; /* asked, gave nothing */
        if (q->also >= 0)
            need[(int)q->also] = 1;
        if (q->also2 >= 0)
            need[(int)q->also2] = 1;
    }
    if (want.signals & (1u << DECK_S_gear))
        need[I_SELM] = 1; /* D or M; the gear shows without it */
}

static int read_item(struct diag_link* link, unsigned i) {
    const struct item* it = &items[i];
    unsigned char uds[3], reply[64];
    const unsigned n = it->sid == 0x22 ? 3 : 2;
    unsigned negative = 0;
    uds[0] = it->sid;
    uds[1] = (unsigned char)(n == 3 ? it->id >> 8 : it->id);
    uds[2] = (unsigned char)it->id;
    const int got = request(link, it->ecu, uds, n, reply, sizeof reply, REQUEST_MS, &negative);
    if (got == -1)
        return -1;
    for (unsigned k = 0; k < I_COUNT; ++k) { /* every item in this same reply (KOMBI D126 holds two) */
        if (items[k].ecu != it->ecu || items[k].sid != it->sid || items[k].id != it->id)
            continue;
        st[k].due = bd_mono_ms() + items[k].period_ms;
        if (got == -2) {
            st[k].fails = 0;
            give_up(k, REFUSED_MS);
            continue;
        }
        if (got < 0) { /* keep the last value: it goes stale by itself in the front end */
            if (++st[k].fails < 3)
                st[k].due = bd_mono_ms() + RETRY_MS;
            else {
                st[k].fails = 3;
                give_up(k, SILENT_MS);
            }
            continue;
        }
        take(k, reply + n, (unsigned)got - n);
    }
    return 0;
}

/* --print: the readings on stdout once a second, for use without the front end */
static void print_values(uint64_t start) {
    static const char* const names[DECK_SIGNAL_COUNT] = {
        "oilT",   "coolant", "iat",  "boost",  "rpm",  "power", "torque", "load",    "pedal",
        "timing", "oilP",    "rail", "lambda", "stft", "ltft",  "frate",  "avgCons", "range",
        "fuelL",  "speed",   "volt", "steer",  "yaw",  "gLong", "gLat",   "gear",    "transT"};
    static const char* const links[] = {"opening", "up", "failed"};
    printf("[%5.1f s] MOST %s", (double)(bd_mono_ms() - start) / 1000.0, frame.link < 3 ? links[frame.link] : "?");
    for (unsigned s = 0; s < DECK_SIGNAL_COUNT; ++s)
        if (frame.valid >> s & 1)
            printf(" %s=%.2f", names[s], frame.value[s]);
    printf("\n");
    fflush(stdout);
}

/* UDS 19 02 AF: DTCs matching status mask 0xAF, 4 bytes each (3 DTC, 1 status). */
static int read_codes(struct diag_link* link) {
    const unsigned char uds[3] = {0x19, 0x02, 0xaf};
    unsigned char reply[MOST_INNER_MAX];
    unsigned negative = 0;
    int n = request(link, DME, uds, 3, reply, sizeof reply, CODES_MS, &negative), count = 0;
    if (n == -1)
        return -1;
    if (n >= (int)sizeof reply)
        n -= (n - 3) % 4; /* a full tunnel reply may end mid-record */
    if (n < 3 || (n - 3) % 4) {
        frame.codes = DECK_CODES_FAILED;
        return 0;
    }
    for (int i = 3; i < n; i += 4) {
        if (!(reply[i + 3] & reply[2] & 0xaf))
            continue;
        if (count < 2) {
            memcpy(frame.code[count], reply + i, 3);
            frame.code_status[count] = reply[i + 3];
        }
        ++count;
    }
    frame.codes = count;
    return 0;
}

int main(int argc, char** argv) {
    struct diag_link_cfg cfg = {0, 6801, DIAG_MOST, DIAG_LOOP, "f36deck", 0};
    struct diag_link link;
    uint64_t sent_at = 0, stop_at = 0;
    unsigned seconds = 0;
    int lost = 0, opened = 0, print = 0;
    uint64_t print_at = 0;
    const uint64_t start = bd_mono_ms();
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--trace"))
            trace = 1;
        else if (!strcmp(argv[i], "--seconds") && i + 1 < argc)
            seconds = (unsigned)strtoul(argv[++i], 0, 10);
        else if (!strcmp(argv[i], "--signals") && i + 1 < argc)
            want.signals = (uint32_t)strtoul(argv[++i], 0, 0);
        else if (!strcmp(argv[i], "--print"))
            print = 1;
        else {
            fprintf(stderr, "Usage: %s [--seconds N] [--signals MASK] [--print] [--trace]\n", argv[0]);
            return 2;
        }
    }
    {
        struct rlimit none;
        memset(&none, 0, sizeof none);
        (void)setrlimit(RLIMIT_CORE, &none);
        signal(SIGSEGV, fatal);
        signal(SIGBUS, fatal);
        signal(SIGILL, fatal);
        signal(SIGFPE, fatal);
        signal(SIGABRT, fatal);
    }
    const pid_t parent = getppid();
    const int fd = gauge_bind(DECK_WORKER_PORT);
    if (fd < 0) { /* port taken: another reader is running */
        perror("f36deck-most socket");
        return 1;
    }
    const struct sockaddr_in to = gauge_local_address(DECK_PLUGIN_PORT);
    memset(&frame, 0, sizeof frame);
    frame.magic = DECK_FRAME_MAGIC;
    frame.codes = DECK_CODES_NONE;
    diag_link_signals();
    diag_link_init(&link, &cfg);
    fputs("READ ONLY / MOST only\n", stderr);
    if (seconds)
        stop_at = bd_mono_ms() + seconds * 1000ull;
    dirty = 1;
    while (diag_running && (stop_at ? bd_mono_ms() < stop_at : getppid() == parent)) {
        struct deck_want w;
        uint64_t now;
        while (recv(fd, &w, sizeof w, 0) == (ssize_t)sizeof w)
            if (w.magic == DECK_WANT_MAGIC && (w.signals != want.signals || w.codes_serial != want.codes_serial)) {
                want = w;
                dirty = 1;
            }
        frame.wanted = want.signals;
        now = bd_mono_ms();
        if ((dirty && now - sent_at >= SEND_MS) || now - sent_at >= BEAT_MS) {
            frame.seq++;
            frame.sent_ms = now;
            (void)sendto(fd, &frame, sizeof frame, 0, (const struct sockaddr*)&to, sizeof to);
            sent_at = now;
            dirty = 0;
        }
        if (print && now - print_at >= 1000) {
            print_values(start);
            print_at = now;
        }
        struct pollfd p = {fd, POLLIN, 0};
        if (!want.signals && want.codes_serial == frame.codes_serial) { /* nothing wanted: idle until asked */
            if (opened)
                diag_link_tick(&link); /* diag_link's watchdog */
            (void)poll(&p, 1, dirty ? SEND_MS : BEAT_MS);
            continue;
        }
        if (!diag_link_up(&link)) {
            if (frame.link != DECK_LINK_OPENING) {
                frame.link = DECK_LINK_OPENING;
                dirty = 1;
            }
            (void)poll(&p, 1, 250);
            continue;
        }
        opened = 1;
        if (frame.link != DECK_LINK_UP) {
            frame.link = DECK_LINK_UP;
            dirty = 1;
        }
#ifdef MOST_HOST
        {
            extern void deck_host_extras(void);
            static int extras = 0;
            if (!extras) {
                deck_host_extras();
                extras = 1;
            }
        }
#endif
        diag_link_tick(&link);
        if (want.codes_serial != frame.codes_serial) {
            frame.codes_serial = want.codes_serial;
            frame.codes = DECK_CODES_BUSY;
            frame.seq++;
            frame.sent_ms = now;
            (void)sendto(fd, &frame, sizeof frame, 0, (const struct sockaddr*)&to, sizeof to);
            lost = read_codes(&link) < 0;
            dirty = 1;
        } else {
            unsigned char need[I_COUNT];
            int pick = -1;
            need_items(need);
            for (unsigned i = 0; i < I_COUNT; ++i)
                if (need[i] && now >= st[i].due && (pick < 0 || st[i].due < st[pick].due))
                    pick = (int)i;
            if (pick < 0) {
                (void)poll(&p, 1, 50);
                continue;
            }
            lost = read_item(&link, (unsigned)pick) < 0;
            derive();
        }
        if (lost) { /* the plugin starts a new one */
            frame.link = DECK_LINK_FAILED;
            frame.valid = 0;
            frame.seq++;
            frame.sent_ms = bd_mono_ms();
            (void)sendto(fd, &frame, sizeof frame, 0, (const struct sockaddr*)&to, sizeof to);
            break;
        }
    }
    diag_link_close(&link);
    close(fd);
    return lost ? 1 : 0;
}
