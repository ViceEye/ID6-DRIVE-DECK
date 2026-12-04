/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Decoding and scheduling rules of deck_most.c, without a link. */
#define main deck_most_main
#include "../deck_most.c"
#undef main
static int failed = 0;
#define CHECK(c)                                               \
    do {                                                       \
        if (!(c)) {                                            \
            ++failed;                                          \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
        }                                                      \
    } while (0)
#define NEAR(a, b) (fabs((a) - (b)) < 0.005)
static void give(unsigned i, unsigned a, unsigned b) {
    unsigned char d[2] = {(unsigned char)a, (unsigned char)b};
    take(i, d, items[i].n);
    derive();
}
static int has(unsigned s) {
    return frame.valid >> s & 1;
}
static void reset(void) {
    memset(st, 0, sizeof st);
    memset(&frame, 0, sizeof frame);
    memset(&want, 0, sizeof want);
    pedal_zero = 36 * PCT;
}
int main(void) {
    reset();
    give(I_OILT, 0x94, 0);
    CHECK(has(DECK_S_oilT) && NEAR(frame.value[DECK_S_oilT], 108));
    give(I_OILT, 0x28, 0);
    CHECK(NEAR(frame.value[DECK_S_oilT], 108)); /* a single 0 C between normal readings: not shown */
    give(I_OILT, 0x94, 0);
    CHECK(NEAR(frame.value[DECK_S_oilT], 108));
    give(I_OILT, 0x28, 0);
    give(I_OILT, 0x29, 0);
    CHECK(NEAR(frame.value[DECK_S_oilT], 1)); /* twice: believed */
    give(I_LAMBDA, 0x10, 0x00);
    CHECK(has(DECK_S_lambda));
    give(I_LAMBDA, 0xff, 0xff);
    CHECK(!has(DECK_S_lambda)); /* engine off */
    give(I_LTFT, 0x80, 0);
    CHECK(has(DECK_S_ltft) && NEAR(frame.value[DECK_S_ltft], 0));
    give(I_LTFT, 0xff, 0);
    CHECK(!has(DECK_S_ltft));
    give(I_LOAD, 0xff, 0);
    CHECK(has(DECK_S_load) && NEAR(frame.value[DECK_S_load], 100)); /* full load is a value */
    give(I_IGND, 0xff, 0xef);
    CHECK(NEAR(frame.value[DECK_S_timing], -1.7));
    give(I_AMB, 0x65, 0x00);
    CHECK(!has(DECK_S_boost));
    give(I_MAP, 0x32, 0x80);
    CHECK(has(DECK_S_boost) && NEAR(frame.value[DECK_S_boost], 0));
    give(I_MAP, 0x64, 0x00);
    CHECK(NEAR(frame.value[DECK_S_boost], 0.99)); /* 200 kPa absolute, 101 ambient */
    give(I_TQA, 0x8d, 0);
    CHECK(!has(DECK_S_torque));
    give(I_TQR, 0x01, 0x69);
    CHECK(NEAR(frame.value[DECK_S_torque], 57.76));
    CHECK(!has(DECK_S_power));
    give(I_RPM, 0x0b, 0x94);
    CHECK(NEAR(frame.value[DECK_S_power], 57.76 * 741 / 9549));
    give(I_FUELG, 0x00, 0x64);
    CHECK(NEAR(frame.value[DECK_S_frate], 2 * 3600 / 745.0));
    give(I_FUEL, 0x3b, 0);
    CHECK(NEAR(frame.value[DECK_S_fuelL], 59 * PCT / 100 * 60));
    give(I_PEDAL, 36, 0);
    CHECK(NEAR(frame.value[DECK_S_pedal], 0));
    give(I_PEDAL, 37, 0);
    CHECK(NEAR(frame.value[DECK_S_pedal], 0));
    give(I_PEDAL, 255, 0);
    CHECK(NEAR(frame.value[DECK_S_pedal], 100));
    give(I_PEDAL, 33, 0);
    give(I_PEDAL, 34, 0);
    CHECK(NEAR(frame.value[DECK_S_pedal], 0)); /* a lower rest position is learnt */
    give(I_PEDAL, 0, 0);
    CHECK(NEAR(frame.value[DECK_S_pedal], 0) && pedal_zero > 8); /* a broken reading is not */
    give(I_PEDE, 0x00, 0x2a);
    CHECK(NEAR(frame.value[DECK_S_pedal], 42)); /* EGS: used as it is */
    give(I_PEDE, 0xff, 0xfe);
    CHECK(NEAR(frame.value[DECK_S_pedal], 0)); /* -2: clamped */
    give(I_PEDE, 0x00, 0x66);
    CHECK(NEAR(frame.value[DECK_S_pedal], 100)); /* 102: clamped */
    give(I_PEDE, 0x00, 0xc8);
    give(I_PEDAL, 255, 0);
    CHECK(NEAR(frame.value[DECK_S_pedal], 100)); /* 200: no value, P49 stands in */
    {
        unsigned char d[9] = {0x03, 0xcd, 0, 0, 0x03, 0xcd, 0x03, 0xcd, 0};
        take(I_TANKK, d, 9);
        derive();
        CHECK(NEAR(frame.value[DECK_S_fuelL], 973 / 128.0)); /* KOMBI first */
    }
    {
        unsigned char d[8] = {0x03, 0xf2, 0x0a, 0xc8, 0xff, 0xff, 0x03, 0x66};
        take(I_AVGC, d, 8);
        take(I_RANGE, d, 8);
        derive();
        CHECK(NEAR(frame.value[DECK_S_avgCons], 10.10) && NEAR(frame.value[DECK_S_range], 87));
    }
    {
        unsigned char g[2] = {5, 0};
        take(I_FGEAR, g, 1);
        derive();
        CHECK(NEAR(frame.value[DECK_S_gear], 1)); /* D, 1st */
        g[0] = 3;
        take(I_FGEAR, g, 1);
        derive();
        CHECK(NEAR(frame.value[DECK_S_gear], 0)); /* P */
        g[0] = 2;
        take(I_FGEAR, g, 1);
        derive();
        CHECK(NEAR(frame.value[DECK_S_gear], -1)); /* R */
        g[0] = 1;
        take(I_FGEAR, g, 1);
        derive();
        CHECK(NEAR(frame.value[DECK_S_gear], 0.5)); /* N */
        g[0] = 15;
        take(I_FGEAR, g, 1);
        derive();
        CHECK(!has(DECK_S_gear)); /* invalid */
        g[0] = 4;
        take(I_FGEAR, g, 1);
        derive();
        CHECK(!has(DECK_S_gear));
        unsigned char m[4] = {0, 4, 0, 6};
        take(I_SELM, m, 4);
        g[0] = 6;
        take(I_FGEAR, g, 1);
        derive();
        CHECK(NEAR(frame.value[DECK_S_gear], 12)); /* M, 2nd */
    }
    {
        unsigned char y[6] = {0x3f, 0xc0, 0, 0, 0, 2};
        take(I_YAW, y, 6);
        derive();
        CHECK(NEAR(frame.value[DECK_S_yaw], 1.5));
        y[5] = 3;
        take(I_YAW, y, 6);
        derive();
        CHECK(!has(DECK_S_yaw)); /* not plausible */
        unsigned char a[7] = {0xff, 0xff, 0xf8, 0xf8, 0, 0, 3};
        take(I_PINION, a, 7);
        derive();
        CHECK(NEAR(frame.value[DECK_S_steer], -18.0));
    }
    give(I_COOLD, 0x0f, 0x01);
    CHECK(NEAR(frame.value[DECK_S_coolant], 110.95));
    give(I_COOLP, 0x97, 0);
    CHECK(NEAR(frame.value[DECK_S_coolant], 110.95)); /* the DID goes first */
    give_up(I_COOLD, 1000);
    derive();
    CHECK(NEAR(frame.value[DECK_S_coolant], 111)); /* the PID stands in */
    {
        unsigned char need[I_COUNT];
        reset();
        need_items(need);
        for (unsigned i = 0; i < I_COUNT; ++i)
            CHECK(!need[i]);
        want.signals = 1u << DECK_S_power;
        need_items(need);
        CHECK(need[I_TQA] && need[I_TQR] && need[I_RPM] && !need[I_MAP]);
        want.signals = 1u << DECK_S_coolant;
        need_items(need);
        CHECK(need[I_COOLD] && !need[I_COOLP]);
        st[I_COOLD].due = 5;
        give_up(I_COOLD, 1000);
        need_items(need);
        CHECK(need[I_COOLD] && need[I_COOLP]);
        want.signals = 1u << DECK_S_gear;
        need_items(need);
        for (unsigned i = 0; i < I_COUNT; ++i)
            CHECK(!need[i] == !(i == I_FGEAR || i == I_SELM));
    }
    {
        struct diag_link l;
        unsigned char r[8];
        unsigned neg;
        memset(&l, 0, sizeof l);
        l.fd = -1; /* what may never go out */
        const unsigned char vin[] = {0x22, 0xf1, 0x90}, write[] = {0x2e, 0x42, 0x01}, clear[] = {0x14, 0xff, 0xff},
                            reset_[] = {0x11, 0x01}, dtc[] = {0x19, 0x06, 0xaf};
        CHECK(request(&l, DME, vin, 3, r, 8, 1, &neg) == -3);
        CHECK(request(&l, DME, write, 3, r, 8, 1, &neg) == -3);
        CHECK(request(&l, DME, clear, 3, r, 8, 1, &neg) == -3);
        CHECK(request(&l, DME, reset_, 2, r, 8, 1, &neg) == -3);
        CHECK(request(&l, DME, dtc, 3, r, 8, 1, &neg) == -3);
    }
    printf(failed ? "%d failed\n" : "reader rules: all passed\n", failed);
    return failed != 0;
}
