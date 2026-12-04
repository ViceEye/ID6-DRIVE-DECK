# SPDX-License-Identifier: GPL-3.0-or-later
# Host test of the reader against the ID6 apps' fake MOST tunnel and DME (macOS / Linux).
# The car build is ../scripts/build-reader.sh.
ID6 ?= ../third_party/id6-apps/source/native
CC ?= cc
B = ../build/reader
COMMON = $(ID6)/src/common/gauge_core.c $(ID6)/src/common/diag_link.c $(wildcard $(ID6)/src/common/most/*.c)
FAKE = $(ID6)/tests/fake_most_env.c $(ID6)/tests/fake_dsi.c $(B)/fake_dme.c tests/fake_extra.c
FLAGS = -O2 -std=c99 -Wall -Wextra -Werror -pthread -DMOST_HOST -I$(ID6)/src/common -I$(ID6)/tests -I../src/app/wire
.PHONY: test
test: $(B)/deck-most-host $(B)/unit
	$(B)/unit
	python3 -I tests/reader_test.py $(B)/deck-most-host
# The ID6 fake DME, patched to answer as the control unit asked (not always 12) and to hold 64 replies (not 24).
$(B)/fake_dme.c: $(ID6)/tests/fake_dme.c
	mkdir -p $(B)
	sed -e 's/#define MAX_RAW     24/#define MAX_RAW     64/' \
	    -e 's/^static pthread_t g_thr;/static uint8_t g_ecu = 0x12;\nstatic pthread_t g_thr;/' \
	    -e 's/data\[dn++\] = 0x12;/data[dn++] = g_ecu;/' \
	    -e 's/    memcpy(g.slot, w->bytes + TUNNEL_HDR, n);/    g_ecu = w->bytes[6];\n&/' $< > $@
$(B)/deck-most-host: deck_most.c $(FAKE) ../src/app/wire/deck_frame.h ../src/app/gen/deck_signals.h
	$(CC) $(FLAGS) deck_most.c $(COMMON) $(FAKE) -lm -o $@
$(B)/unit: tests/unit.c deck_most.c $(FAKE) ../src/app/wire/deck_frame.h
	$(CC) $(FLAGS) -Wno-unused-function tests/unit.c $(COMMON) $(FAKE) -lm -o $@
