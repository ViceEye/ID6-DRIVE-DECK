/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Host test only: replies the ID6 fake DME does not have. */
#include <stdlib.h>
#include <string.h>
#include "fake_dme.h"
#define RAW(prefix, ...)                          \
    do {                                          \
        static const uint8_t r[] = {__VA_ARGS__}; \
        fake_dme_raw(prefix, r, sizeof r);        \
    } while (0)
void deck_host_extras(void);
void deck_host_extras(void) {
    const char* mode = getenv("DECK_FAKE");
    if (mode && strstr(mode, "no-4300"))
        fake_dme_refuse("224300", 0x31, 0); /* coolant must come from PID 05 */
    if (mode && strstr(mode, "refuse"))
        fake_dme_tunnel_refused(1); /* outer 7F 31 for everything */
    if (mode && strstr(mode, "drop"))
        fake_dme_drop_link_after(30);
    RAW("0105", 0x41, 0x05, 0x97);                   /* 111 C */
    RAW("015C", 0x41, 0x5C, 0x94);                   /* 108 C */
    RAW("0104", 0x41, 0x04, 0x26);                   /* 14.9 % */
    RAW("0149", 0x41, 0x49, 0x49);                   /* 28.6 % raw, (28.6 - 14.1) / 85.9 = 16.9 % */
    RAW("0106", 0x41, 0x06, 0x82);                   /* +1.6 % */
    RAW("0107", 0x41, 0x07, 0xFF);                   /* engine off: no value */
    RAW("019D", 0x41, 0x9D, 0x00, 0x64, 0x00, 0x64); /* 2.00 g/s */
    RAW("012F", 0x41, 0x2F, 0x3B);                   /* 23.1 % -> 13.9 L */
    RAW("0142", 0x41, 0x42, 0x35, 0xD4);             /* 13.780 V */
    RAW("0162", 0x41, 0x62, 0x8D);                   /* 16 % */
    RAW("0163", 0x41, 0x63, 0x01, 0x69);             /* 361 Nm */
    RAW("22DA12", 0x62, 0xDA, 0x12, 0x00, 0x81);     /* 81 C, of 18 */
    if (mode && strstr(mode, "no-egs"))
        fake_dme_refuse("22DA2C", 0x31, 0); /* pedal must come from P49 */
    else
        RAW("22DA2C", 0x62, 0xDA, 0x2C, 0x00, 0x2A); /* 42 %, of 18 */
    RAW("22D126", 0x62, 0xD1, 0x26, 0x03, 0xF2, 0x0A, 0xC8, 0xFF, 0xFF, 0x03,
        0x66);                                                           /* 10.10 L/100km, 27.6 km/h, -, 87 km, of 60 */
    RAW("22DBD9", 0x62, 0xDB, 0xD9, 0x3F, 0xC0, 0x00, 0x00, 0x00, 0x02); /* yaw 1.5 deg/s, valid; of 1C */
    RAW("22DBDA", 0x62, 0xDB, 0xDA, 0x3E, 0x48, 0xD7, 0x17, 0x00, 0x02); /* lateral 0.02 g, valid */
    RAW("22DBDB", 0x62, 0xDB, 0xDB, 0xBD, 0xC8, 0xD7, 0x17, 0x00, 0x03); /* longitudinal -0.01 g, "not plausible" */
    RAW("22DB57", 0x62, 0xDB, 0x57, 0x00, 0x00, 0x07, 0x0B, 0x00, 0x00, 0x03);             /* pinion 18.03 deg, of 30 */
    RAW("22DABC", 0x62, 0xDA, 0xBC, 0x06, 0x00, 0x00, 0x00, 0x00, 0x0B, 0x94, 0x00);       /* 2nd gear, of 40 */
    RAW("22DA27", 0x62, 0xDA, 0x27, 0x00, 0x04, 0x00, 0x06, 0x00, 0x00);                   /* lever in M, of 18 */
    RAW("22D11F", 0x62, 0xD1, 0x1F, 0x03, 0xCD, 0x00, 0x00, 0x03, 0xCD, 0x03, 0xCD, 0x00); /* 7.6 L, of 60 */
}
