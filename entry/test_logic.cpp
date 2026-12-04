// SPDX-License-Identifier: GPL-3.0-or-later
// Host test of entry_logic.h: c++ -std=gnu++98 test_logic.cpp && ./a.out
#include "entry_logic.h"
#include <stdio.h>
#include <string>
using namespace entry;
static int failed = 0;
#define CHECK(c)                                                                         \
    do {                                                                                 \
        if (!(c)) {                                                                      \
            ++failed;                                                                    \
            printf("FAIL %s:%d %s   log=[%s]\n", __FILE__, __LINE__, #c, f.log.c_str()); \
        }                                                                                \
    } while (0)
struct Fake : Host {
    std::string log;
    bool running, canStart, reader;
    int starts, readers, stops;
    Fake() : running(true), canStart(true), reader(false), starts(0), readers(0), stops(0) {}
    void send(const char* t) { log += std::string(t) + " "; }
    void trigger(unsigned e) {
        log += e == EV_GUARD ? "GUARD " : e == EV_CENTER_BASE ? "CB " : e == EV_CENTER_GUARD ? "CG " : "? ";
    }
    bool deckRunning() { return running; }
    bool launchDeck() {
        ++starts;
        running = canStart;
        return canStart;
    }
    bool readerRunning() { return reader; }
    bool startReader() {
        ++readers;
        reader = canStart;
        return canStart;
    }
    void stopReader() { ++stops; }
    void note(const char*, long) {}
    std::string take() {
        std::string s = log;
        log.clear();
        return s;
    }
};
static void run(Logic& l, Ms& now, Ms ms) {
    for (Ms e = now + ms; now < e; now += 20)
        l.tick(now);
}
static void open(Logic& l, Fake& f, Ms& now) { // from the menu: BASE, focus centred
    l.focus(ST_BASE, true, now);
    l.select(ST_BASE, CENTER, now += 20);
    run(l, now, 500);
    f.take();
}
static void deeper(Logic& l, Fake& f, Ms& now) { // push -> detail: GUARD on top
    l.press(CENTER, now);
    l.reply("press 1", now += 10);
    l.focus(ST_BASE, false, now += 100);
    l.focus(ST_GUARD, true, now += 50);
    l.select(ST_GUARD, CENTER, now += 20);
    run(l, now, 500);
    f.take();
}
int main() {
    {
        Fake f;
        Logic l(f);
        Ms t = 1000; // menu preview only: nothing may happen
        l.select(ST_BASE, 0, t);
        l.press(0, t);
        l.tick(t);
        CHECK(f.take() == "");
        CHECK(l.nextTick() == 0);
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000; // entering
        l.select(ST_BASE, 0, t);
        l.focus(ST_BASE, true, t += 10);
        CHECK(f.take() == "show CB ");
        l.select(ST_BASE, CENTER, t += 20);
        l.reply("show 0", t);
        CHECK(f.take() == "");
        CHECK(l.onScreen());
        l.select(ST_BASE, CENTER + 1, t += 5);
        l.select(ST_BASE, CENTER + 2, t += 5);
        l.select(ST_BASE, CENTER + 1, t += 5);
        CHECK(f.take() == "right right left ");
        run(l, t, 340);
        CHECK(f.take() == "CB ");
        l.select(ST_BASE, CENTER, t += 20);
        CHECK(f.take() == ""); // recentred when still
        run(l, t, 2000);
        CHECK(f.take() == "show show show show ");
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000;
        open(l, f, t); // 60 detents without a pause: none lost, focus pulled back near the edge
        int at = CENTER, rights = 0;
        std::string s;
        for (int i = 0; i < 60; ++i) {
            ++at;
            l.select(ST_BASE, at, t += 4);
            s = f.take();
            for (size_t p = 0; (p = s.find("right", p)) != std::string::npos; ++p)
                ++rights;
            if (s.find("CB") != std::string::npos) {
                at = CENTER;
                l.select(ST_BASE, at, t += 4);
                CHECK(f.take() == "");
            }
        }
        CHECK(rights == 60);
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000;
        open(l, f, t); // push on a tab: level stays 0, nothing else happens
        l.press(CENTER, t);
        CHECK(f.take() == "press ");
        l.reply("press 0", t += 10);
        run(l, t, 100);
        CHECK(f.take() == "");
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000;
        open(l, f, t); // push -> detail: GUARD once, deck never hidden; then BACK
        l.press(CENTER, t);
        l.reply("press 1", t += 10);
        CHECK(f.take() == "press GUARD ");
        l.press(CENTER, t += 5);
        l.reply("show 1", t += 5);
        CHECK(f.take() == ""); // not twice
        l.focus(ST_BASE, false, t += 90);
        run(l, t, 60);
        l.focus(ST_GUARD, true, t);
        CHECK(f.take() == "show CG ");
        l.reply("show 1", t += 10);
        l.select(ST_GUARD, CENTER, t += 10);
        l.select(ST_GUARD, CENTER - 1, t += 600);
        CHECK(f.take() == "left ");
        l.focus(ST_GUARD, false, t += 500);
        l.focus(ST_BASE, true, t += 45);
        CHECK(f.take() == "show CB back ");
        l.reply("show 1", t += 5);
        CHECK(f.take() == ""); // the answer to an older "show": must not reopen
        l.reply("back 0", t += 5);
        run(l, t, 400);
        CHECK(f.take().find("GUARD") == std::string::npos);
        CHECK(l.onScreen());
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000;
        open(l, f, t); // GUARD's first button reports before GUARD has the focus,
        l.press(CENTER, t);
        l.reply("press 1", t += 10);
        f.take(); // and the centre comes long after SYNC_MS: neither is the knob
        l.select(ST_GUARD, 0, t += 20);
        CHECK(f.take() == "");
        l.focus(ST_BASE, false, t += 90);
        l.focus(ST_GUARD, true, t += 40);
        l.select(ST_GUARD, 0, t += 10);
        run(l, t, 900);
        f.take();
        l.select(ST_GUARD, CENTER, t);
        CHECK(f.take() == "");
        l.select(ST_GUARD, CENTER + 1, t += 30);
        CHECK(f.take() == "right ");
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000;
        open(l, f, t);
        deeper(l, f, t); // pick list -> settings: GUARD again
        l.focus(ST_GUARD, false, t);
        l.focus(ST_BASE, true, t += 45);
        f.take();
        l.reply("back 1", t += 10);
        CHECK(f.take() == "GUARD ");
        l.focus(ST_BASE, false, t += 90);
        l.focus(ST_GUARD, true, t += 50);
        CHECK(f.take() == "show CG ");
        CHECK(l.onScreen());
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000;
        open(l, f, t); // BACK at the top: iDrive goes to the menu by itself
        l.focus(ST_BASE, false, t);
        run(l, t, 200);
        CHECK(f.take() == "hide ");
        l.reply("hide 1", t);
        CHECK(l.nextTick() == 500);
        f.reader = false;
        run(l, t, 100);
        CHECK(l.nextTick() == 0);
        l.select(ST_BASE, 3, t);
        l.press(3, t);
        CHECK(f.take() == "");
        l.focus(ST_BASE, true, t += 5000);
        CHECK(f.take() == "show CB ");
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000;
        open(l, f, t);
        deeper(l, f, t); // MENU out of a detail, entered again later: detail is still open
        l.focus(ST_GUARD, false, t);
        run(l, t, 300);
        l.reply("hide 1", t);
        f.take();
        l.focus(ST_BASE, true, t += 8000);
        CHECK(f.take() == "show CB ");
        l.reply("show 1", t += 10);
        CHECK(f.take() == "GUARD ");
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000;
        open(l, f, t);
        deeper(l, f, t); // the deck does not answer BACK: stay on BASE, no loop
        l.focus(ST_GUARD, false, t);
        l.focus(ST_BASE, true, t += 40);
        f.take();
        run(l, t, 400);
        CHECK(f.take().find("GUARD") == std::string::npos);
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000;
        open(l, f, t); // settings from the option menu
        l.focus(ST_BASE, false, t);
        run(l, t, 200);
        f.take();
        l.settings(t);
        CHECK(f.take() == "settings ");
        l.reply("settings 1", t += 10);
        CHECK(f.take() == "");
        l.focus(ST_GUARD, true, t += 80);
        CHECK(f.take() == "show CG ");
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000;
        open(l, f, t); // hide is repeated until acknowledged, then silence
        l.focus(ST_BASE, false, t);
        run(l, t, 1300);
        CHECK(f.take() == "hide hide hide ");
        l.reply("hide 1", t);
        f.reader = false;
        run(l, t, 2000);
        CHECK(f.take() == "");
        CHECK(l.nextTick() == 0);
    }
    {
        Fake f;
        f.running = false;
        f.canStart = false;
        Logic l(f);
        Ms t = 10000;
        open(l, f, t);
        run(l, t, 60000);
        CHECK(f.starts == 5);
        CHECK(f.readers <= 3);
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000;
        open(l, f, t); // GUARD refused by iDrive: not asked again at once, the knob still works
        l.press(CENTER, t);
        l.reply("press 1", t += 10);
        f.take();
        run(l, t, 900);
        CHECK(f.take().find("GUARD") == std::string::npos);
        run(l, t, 200);
        l.select(ST_BASE, CENTER + 1, t);
        CHECK(f.take().find("right") != std::string::npos);
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000;
        open(l, f, t); // focus already in the centre on opening: no SELECT comes, turning still works
        l.focus(ST_BASE, false, t);
        run(l, t, 300);
        l.focus(ST_BASE, true, t += 100);
        run(l, t, 500);
        f.take();
        l.select(ST_BASE, CENTER - 1, t);
        CHECK(f.take() == "left ");
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000;
        open(l, f, t);
        CHECK(f.readers == 1); // the MOST reader: while on screen, and 3 s after
        l.focus(ST_BASE, false, t);
        run(l, t, 300);
        l.reply("hide 0", t);
        run(l, t, 2000);
        CHECK(f.stops == 0);
        CHECK(l.nextTick() == 500);
        l.focus(ST_BASE, true, t);
        run(l, t, 1000);
        CHECK(f.stops == 0 && f.readers == 1); // back in time: kept
        l.focus(ST_BASE, false, t);
        run(l, t, 300);
        l.reply("hide 0", t);
        run(l, t, 3500);
        CHECK(f.stops == 1);
        f.reader = false;
        run(l, t, 1000);
        CHECK(f.readers == 1);
        CHECK(l.nextTick() == 0);
        l.focus(ST_BASE, true, t);
        run(l, t, 100);
        CHECK(f.readers == 2); // opened again: at once
    }
    {
        Fake f;
        Logic l(f);
        Ms t = 1000;
        open(l, f, t); // it keeps ending: started less and less often
        for (int i = 0; i < 6000; ++i) {
            f.reader = false;
            run(l, t, 100);
        }
        CHECK(f.readers >= 12 && f.readers <= 20);
    }
    printf(failed ? "%d failed\n" : "entry logic: all passed\n", failed);
    return failed != 0;
}
