// SPDX-License-Identifier: GPL-3.0-or-later
// F36Entry's logic without BMW types, so test_logic.cpp can run it on the host.
// iDrive behaviour it relies on:
//   - each knob detent moves the focus one button along the page's off-screen button row and sends its selectAction
//   - focus (event 1) of a state means it is on screen; visible (event 11) also comes for menu previews
//   - BACK / tilt left cannot be refused: the guard page closes and the base page under it gets the focus
//   - OPTION takes the focus away; our entry in iDrive's option menu sends an action
//   - moving the focus to a page already in the history, or to a native menu, pushes it again and BACK loops, so
//     GUARD is only ever opened above BASE and every way back is iDrive's own BACK
// Pages: BASE (the menu entry's target) is the deck at its top level; BACK there returns to the menu. While the deck is
// at level 1 (detail, settings, pick list) GUARD is on top; BACK closes it, BASE gets the focus and the deck is sent
// "back". If it is still at level 1, GUARD is opened again. The deck is on screen while either page has the focus.
#ifndef F36_ENTRY_LOGIC_H
#define F36_ENTRY_LOGIC_H

#include <string.h>

namespace entry {

enum { BUTTONS = 55, CENTER = 27, EDGE = 10 };
enum Event { EV_GUARD = 70, EV_CENTER_BASE = 80, EV_CENTER_GUARD = 81 }; // event ids in the plugin XML
enum State { ST_BASE = 100, ST_GUARD = 101 };
typedef unsigned long long Ms;

const Ms HIDE_MS = 150;        // after a page loses the focus, wait this long for the other one before hiding
const Ms BACK_WINDOW_MS = 600; // BASE focus this soon after GUARD's loss is a BACK
const Ms REPLY_MS = 300;       // wait this long for the deck's answer to press / back
const Ms GUARD_MS = 1000;      // GUARD asked for and not open yet: do not ask again within this
const Ms SYNC_MS = 400;        // wait this long for the focus to land on the centre button
const Ms IDLE_CENTER_MS = 300; // knob still for this long: bring the focus back to the centre
const Ms BEAT_MS = 500;        // "show" repeat while on screen; without it the deck hides itself
const Ms RETRY_MS = 3000;      // between two starts of the deck
const unsigned MAX_LAUNCHES = 5;
const Ms LINGER_MS = 3000; // hidden this long: the reader is stopped, freeing MOST for other apps
const Ms READER_MIN_MS = 3000, READER_MAX_MS = 60000; // between two starts; doubled while it keeps ending early
const Ms READER_GOOD_MS = 30000;

class Host {
public:
    virtual ~Host() {}
    virtual void send(const char* text) = 0;  // to the deck's control port
    virtual void trigger(unsigned event) = 0; // an XML event: moves iDrive's focus
    virtual bool deckRunning() = 0;           // also reaps it when it ended
    virtual bool launchDeck() = 0;
    virtual bool readerRunning() = 0; // the MOST reader; also reaps it
    virtual bool startReader() = 0;
    virtual void stopReader() = 0; // asks it to end without waiting; it closes MOST, then exits
    virtual void note(const char* what, long n) = 0;
};

class Logic {
public:
    explicit Logic(Host& h)
        : h_(h), want_(false), base_(false), guard_(false), guardLost_(false), guardLostAt_(0), guardAsked_(0),
          hideAt_(0), backAt_(0), replyUntil_(0), syncUntil_(0), idx_(CENTER), centering_(false), centerUntil_(0),
          lastTurn_(0), turned_(false), lastBeat_(0), launches_(0), retryAt_(0), hidePending_(false), hideTries_(0),
          hideSent_(0), hiddenAt_(0), readerUp_(false), readerAsked_(false), readerAt_(0), readerNext_(0),
          readerWait_(READER_MIN_MS) {}

    void focus(unsigned state, bool on, Ms now) {
        if (state == ST_GUARD)
            guard_ = on;
        else if (state == ST_BASE)
            base_ = on;
        else
            return;
        if (!on) {
            if (state == ST_GUARD) {
                guardLost_ = true;
                guardLostAt_ = now;
            }
            if (!base_ && !guard_)
                hideAt_ = now + HIDE_MS;
            syncUntil_ = 0;
            turned_ = false;
            centering_ = false;
            idx_ = -100; // unknown until the next page reports
            return;
        }
        hideAt_ = 0;
        guardAsked_ = 0;
        const bool back = state == ST_BASE && guardLost_ && now - guardLostAt_ <= BACK_WINDOW_MS; // BACK or tilt left
        guardLost_ = false;
        show(now);
        startSync(now);
        if (back) {
            backAt_ = now;
            h_.send("back");
            replyUntil_ = now + REPLY_MS;
        } else
            backAt_ = 0;
    }

    // Deck reply "<verb> <level>"; level 1 while a detail, the settings or the pick list is open.
    void reply(const char* text, Ms now) {
        if (!strncmp(text, "hide ", 5)) {
            hidePending_ = false;
            return;
        }
        const char* sp = strchr(text, ' ');
        if (!sp)
            return;
        const bool isBack = !strncmp(text, "back ", 5), isShow = !strncmp(text, "show ", 5);
        if (backAt_ && !isBack)
            return; // answers a request from before "back": stale
        if (isBack)
            backAt_ = 0;
        if (!isShow)
            replyUntil_ = 0;
        if (sp[1] == '1' && base_ && !guardAsked_)
            askGuard(now);
    }

    // A page being opened (or previewed) reports its first button before it has the focus: only the focused page counts.
    void select(unsigned state, unsigned i, Ms now) {
        if (i >= BUTTONS)
            return;
        if (!(state == ST_GUARD ? guard_ : base_))
            return;
        const int from = idx_;
        idx_ = static_cast<int>(i);
        if (syncUntil_) { // just opened: wherever it lands is the start
            if (i == CENTER)
                syncUntil_ = 0;
            return;
        }
        if (centering_ && i == CENTER) { // our own recentring, not the knob
            centering_ = false;
            return;
        }
        const int d = idx_ - from;
        if (d != 1 && d != -1)
            return; // not a detent
        h_.send(d > 0 ? "right" : "left");
        lastTurn_ = now;
        turned_ = true;
        if (idx_ < EDGE || idx_ >= BUTTONS - EDGE)
            center(now);
    }

    void press(unsigned i, Ms now) {
        if (!onPage() || i >= BUTTONS || guardAsked_)
            return; // a second push while GUARD is on its way is not ours
        h_.send("press");
        replyUntil_ = now + REPLY_MS;
    }

    void settings(Ms now) { // our entry in iDrive's option menu
        h_.send("settings");
        guardAsked_ = now; // the entry's own action opens GUARD
    }

    void tick(Ms now) {
        if (hideAt_ && now >= hideAt_) {
            hideAt_ = 0;
            hide(now);
        }
        if (replyUntil_ && now >= replyUntil_) {
            replyUntil_ = 0;
            if (backAt_) {
                backAt_ = 0;
                h_.note("no answer to back", 0);
            }
        }
        if (guardAsked_ && now - guardAsked_ >= GUARD_MS) {
            guardAsked_ = 0;
            h_.note("guard page did not open", 0);
        }
        if (syncUntil_ && now >= syncUntil_) {
            syncUntil_ = 0;
            if (idx_ < 0)
                idx_ = CENTER; // no report: the focus already was there
        }
        if (centering_ && now >= centerUntil_)
            centering_ = false;
        if (turned_ && onPage() && now - lastTurn_ >= IDLE_CENTER_MS) {
            turned_ = false;
            if (idx_ != CENTER)
                center(now);
        }
        tickReader(now);
        const bool running = h_.deckRunning();
        if (want_) {
            if (!running && now >= retryAt_ && launches_ < MAX_LAUNCHES) {
                ++launches_;
                retryAt_ = now + RETRY_MS;
                h_.note(h_.launchDeck() ? "deck started" : "deck did not start", launches_);
            }
            if (now - lastBeat_ >= BEAT_MS) {
                lastBeat_ = now;
                h_.send("show");
            }
        } else if (hidePending_ && now - hideSent_ >= BEAT_MS) { // "hide" not acknowledged: repeat
            if (++hideTries_ > 5 || !running)
                hidePending_ = false;
            else {
                hideSent_ = now;
                h_.send("hide");
            }
        }
    }

    // ms until tick() is needed again; 0 = not needed
    unsigned nextTick() const {
        if (hideAt_ || replyUntil_ || syncUntil_ || centering_ || turned_)
            return 20;
        if (want_ || hidePending_ || guardAsked_ || readerUp_)
            return 500;
        return 0;
    }

    bool onScreen() const { return want_; }

private:
    bool onPage() const { return base_ || guard_; }
    void askGuard(Ms now) {
        guardAsked_ = now;
        h_.trigger(EV_GUARD);
    }
    void show(Ms now) {
        want_ = true;
        hidePending_ = false;
        lastBeat_ = now;
        h_.send("show");
    }
    void hide(Ms now) {
        if (!want_)
            return;
        want_ = false;
        hiddenAt_ = now;
        hidePending_ = true;
        hideTries_ = 0;
        hideSent_ = now;
        h_.send("hide");
    }
    void tickReader(Ms now) {
        const bool up = h_.readerRunning();
        if (readerUp_ && !up) { // it ended (link lost or stopped)
            readerWait_ = now - readerAt_ >= READER_GOOD_MS || readerAsked_ ? READER_MIN_MS
                          : readerWait_ * 2 > READER_MAX_MS                 ? READER_MAX_MS
                                                                            : readerWait_ * 2;
            readerNext_ = readerAsked_ ? now : now + readerWait_;
        }
        readerUp_ = up;
        if (want_ && !up && now >= readerNext_) {
            readerAt_ = now;
            readerAsked_ = false;
            readerUp_ = h_.startReader();
            if (!readerUp_) {
                readerWait_ = READER_MAX_MS;
                readerNext_ = now + READER_MAX_MS;
                h_.note("reader did not start", 0);
            }
        } else if (!want_ && up && !readerAsked_ && now - hiddenAt_ >= LINGER_MS) {
            readerAsked_ = true;
            h_.stopReader();
        }
    }
    void toCentre() { h_.trigger(guard_ ? EV_CENTER_GUARD : EV_CENTER_BASE); }
    void startSync(Ms now) {
        syncUntil_ = now + SYNC_MS;
        centering_ = false;
        turned_ = false;
        toCentre();
    }
    void center(Ms now) {
        if (centering_ || guardAsked_)
            return;
        centering_ = true;
        centerUntil_ = now + SYNC_MS;
        toCentre();
    }

    Host& h_;
    bool want_, base_, guard_, guardLost_;
    Ms guardLostAt_, guardAsked_, hideAt_, backAt_, replyUntil_, syncUntil_;
    int idx_;
    bool centering_;
    Ms centerUntil_, lastTurn_;
    bool turned_;
    Ms lastBeat_;
    unsigned launches_;
    Ms retryAt_;
    bool hidePending_;
    unsigned hideTries_;
    Ms hideSent_, hiddenAt_;
    bool readerUp_, readerAsked_;
    Ms readerAt_, readerNext_, readerWait_;
};

} // namespace entry
#endif
