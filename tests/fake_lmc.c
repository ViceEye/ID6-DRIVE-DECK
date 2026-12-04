/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Stand-in for LayerManagerControl in the QNX emulator (scripts/qnx-sim.sh, no shell for fake_lmc.sh): layer
 * 0x80000000's render order lives in /dev/shmem/fake-lmc-order (default "1290 256": a dead deck's surface still on
 * top) and every surface exists. Covers the spawn, pipe and read-back path of "deck layer-off" on QNX 6.5's libc. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char* kOrder = "/dev/shmem/fake-lmc-order";
int main(int argc, char** argv) {
    unsigned ids[16], n = 0;
    FILE* f = fopen(kOrder, "r");
    if (f) {
        while (n < 16 && fscanf(f, "%u", &ids[n]) == 1)
            n++;
        fclose(f);
    } else {
        ids[0] = 1290;
        ids[1] = 256;
        n = 2;
    }
    if (argc >= 4 && !strcmp(argv[1], "get") && !strcmp(argv[2], "layer")) {
        printf("layer 2147483648 (0x80000000)\n- visibility:           1\n- surface render order: ");
        for (unsigned i = 0; i < n; i++)
            printf("%u(0x%x), ", ids[i], ids[i]);
        printf("\n");
        return 0;
    }
    if (argc >= 7 && !strcmp(argv[1], "set") && !strcmp(argv[2], "layer")) {
        char* s = argv[6];
        f = fopen(kOrder, "w");
        if (!f)
            return 1;
        while (*s) {
            char* e;
            unsigned long v = strtoul(s, &e, 16);
            if (e == s)
                break;
            fprintf(f, "%lu ", v);
            s = *e == ',' ? e + 1 : e;
        }
        fclose(f);
        return 0;
    }
    if (argc >= 4 && !strcmp(argv[2], "surface")) {
        if (!strcmp(argv[1], "get"))
            printf("surface %s\n- original size:      x=1120, y=424\n- visibility:         0\n", argv[3]);
        return 0;
    }
    fprintf(stderr, "fake: unknown command\n");
    return 1;
}
