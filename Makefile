# SPDX-License-Identifier: GPL-3.0-or-later
# Entry points. The work is done by scripts/*.sh, which read local.env (see local.env.example).
#
#   make host        build deck / deck-feed / deck-tests / layer-tests for this machine (build/host)
#   make test        every test that runs here: no head unit, no Docker image (scripts/test.sh)
#   make view        open the dashboard in a window with made-up driving data (needs SDL2)
#   make snapshots   render every page to build/shots/*.png and compare with tests/golden/
#   make qnx         cross-compile the deck for the head unit (Docker image, car libraries)
#   make reader      cross-compile the reader deck-most
#   make entry       build the iDrive entry plugin
#   make package     dist/: what install/install.sh copies to the car
#   make all         test + qnx + reader + entry + package
#   make font        re-cut the pixel font subset after changing UI text (tools/make_font_px.py)
#   make format      format C/C++ (clang-format) and Python (Black); scripts/format.sh --check only reports
#   make sim         run the QNX build on QNX 6.5 in QEMU (scripts/qnx-sim.sh)
#   make clean       remove build/ and dist/
.PHONY: host test view snapshots qnx reader entry package all font format sim clean

host:
	@[ -f build/host/build.ninja ] || cmake -S . -B build/host -G Ninja
	cmake --build build/host

test:
	scripts/test.sh

view: host
	./build/host/deck view --demo drive

snapshots: host
	scripts/check-snapshots.sh

qnx:
	scripts/build-qnx.sh

reader:
	scripts/build-reader.sh

entry:
	scripts/build-entry.sh

package:
	scripts/package.sh

all: test qnx reader entry package

font:
	scripts/make-font.sh

format:
	scripts/format.sh

sim:
	scripts/qnx-sim.sh

clean:
	rm -rf build dist
