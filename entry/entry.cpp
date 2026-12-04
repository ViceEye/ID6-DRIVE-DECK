// SPDX-License-Identifier: GPL-3.0-or-later
// F36Entry RHMI plugin: puts "Drive Deck" in the vehicle menu, shows / hides the deck with the page and forwards the
// knob to the deck as text commands (UDP 127.0.0.1:42892). The logic is in entry_logic.h.
// Must build as gnu++98 without exceptions for the head unit's C++ runtime (scripts/build-entry.sh).
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "entry_logic.h"
#include "LayerOrder.h" // src/platform

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern void updateModelW(bmw::PluginApp* self, unsigned model, const bmw::BasicString<unsigned short>& text) __asm__(
    "_ZN3bmw9PluginApp11updateModelEjRKNS_11BasicStringItEE");

namespace {
const char kTrace[] = "/var/opt/hmi/data/ID5/F36Entry.log";
const long kTraceMax = 65536;
const unsigned short kDeckPort = 42892;
const unsigned kKey = 0x46333645u; // "F36E": marks our timer messages
// Install directories of deck, deck-most and ui-px/, tried in order.
const char* const kHomes[] = {"/var/opt/hmi/data/ID5/F36DeckUI", "/var/opt/hmi/data/ID5/Plugins/F36Entry",
                              "/var/opt/hmi/data/rw/Plugins/F36Entry"};

entry::Ms nowMs() {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<entry::Ms>(t.tv_sec) * 1000ull + static_cast<entry::Ms>(t.tv_nsec / 1000000);
}
void trace(const char* format, ...) {
    struct stat info;
    const bool full = stat(kTrace, &info) == 0 && info.st_size > kTraceMax;
    FILE* f = fopen(kTrace, full ? "w" : "a");
    if (!f)
        return;
    fprintf(f, "%llu ", nowMs());
    va_list a;
    va_start(a, format);
    vfprintf(f, format, a);
    va_end(a);
    fputc('\n', f);
    fclose(f);
}
} // namespace

class Entry : public bmw::PluginApp, private entry::Host {
public:
    typedef bmw::Delegate<bool, const bmw::Parcel&> Handler;
    Entry(bmw::IDispatcher& d, bmw::BasicString<char> n, unsigned ma, unsigned mi, bmw::RHMIInterfaceVersion v,
          const bmw::Bundle& c, const bmw::Bundle& r)
        : PluginApp(d, n, ma, mi, v, c, r), logic_(*this), socket_(-1), child_(-1), reader_(-1), deckSeen_(false),
          gen_(0), timerDue_(0) {
        trace("constructed");
    }
    virtual ~Entry() {
        trace("destroyed");
        end();
    }

    virtual bool activate() {
        const bool r = PluginApp::activate();
        trace("activate -> %d", r);
        return r;
    }
    virtual bool onError(unsigned code, const bmw::BasicString<char>& text) {
        const char* const raw = *reinterpret_cast<const char* const*>(&text);
        trace("onError %u: %s", code, raw ? raw : "(null)");
        return true;
    }
    virtual bool stop() {
        trace("stop");
        end();
        return PluginApp::stop();
    }
    virtual bool onFinalize() {
        trace("onFinalize");
        end();
        return true;
    }
    virtual bool onInit() {
        end();
        socket_ = socket(AF_INET, SOCK_DGRAM, 0);
        struct sockaddr_in to;
        memset(&to, 0, sizeof to);
        to.sin_family = AF_INET;
        to.sin_port = htons(kDeckPort);
        to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (socket_ >= 0 && (fcntl(socket_, F_SETFL, O_NONBLOCK) < 0 || fcntl(socket_, F_SETFD, FD_CLOEXEC) < 0 ||
                             connect(socket_, reinterpret_cast<struct sockaddr*>(&to), sizeof to) < 0)) {
            close(socket_);
            socket_ = -1;
        }
        trace("onInit: socket %d", socket_);
        send("quit"); // ends a deck left over from a previous HMI
        Handler h;
        h.m_obj = this;
        h.m_exec = &Handler::execImpl<Entry, &Entry::nothing>;
        for (unsigned i = 0; i < entry::BUTTONS; ++i) {
            addHandler(500u + i, h);
            addHandler(600u + i, h);
            addHandler(800u + i, h);
        }
        addHandler(700u, h);
        addHandler(static_cast<unsigned>(entry::ST_BASE), 1u, h);
        addHandler(static_cast<unsigned>(entry::ST_GUARD), 1u, h);
        text(3001, "");
        text(3002, "\xe4\xbb\xaa\xe8\xa1\xa8\xe6\x9d\xbf\xe8\xae\xbe\xe7\xbd\xae"); // 仪表板设置
        // 仪表程序正在启动
        text(3003, "\xe4\xbb\xaa\xe8\xa1\xa8\xe7\xa8\x8b\xe5\xba\x8f\xe6\xad\xa3\xe5\x9c\xa8\xe5\x90\xaf\xe5\x8a\xa8");
        return true;
    }

    virtual bool invokeCommand(unsigned id, const bmw::Parcel& p) {
        const entry::Ms now = nowMs();
        receive();
        if (id >= 600u && id < 600u + entry::BUTTONS)
            logic_.select(entry::ST_BASE, id - 600u, now);
        else if (id >= 800u && id < 800u + entry::BUTTONS)
            logic_.select(entry::ST_GUARD, id - 800u, now);
        else if (id >= 500u && id < 500u + entry::BUTTONS)
            logic_.press(id - 500u, now);
        else if (id == 700u) {
            trace("settings");
            logic_.settings(now);
        }
        schedule();
        return PluginApp::invokeCommand(id, p);
    }
    virtual bool handleEvent(unsigned component, unsigned event, const bmw::Parcel& p) {
        bool on = false;
        if (event == 1u && (component == entry::ST_BASE || component == entry::ST_GUARD) && p.readBool(on)) {
            trace("state %u focus %d", component, on);
            receive();
            logic_.focus(component, on, nowMs());
            schedule();
        }
        return true;
    }
    virtual bool invokeDataUpdate(unsigned key, const bmw::Parcel& data) {
        if (key != kKey)
            return PluginApp::invokeDataUpdate(key, data);
        unsigned generation = 0;
        if (!data.readUInt32(generation))
            return false;
        if (generation != gen_)
            return true;
        timerDue_ = 0;
        receive();
        logic_.tick(nowMs());
        schedule();
        return true;
    }
    bool nothing(const bmw::Parcel&) { return true; }

private:
    virtual void send(const char* t) {
        if (socket_ >= 0)
            (void)::send(socket_, t, strlen(t), 0);
        if (strcmp(t, "show") != 0)
            trace("-> %s", t);
    }
    virtual void trigger(unsigned event) {
        trace("trigger %u", event);
        triggerEvent(event);
    }
    static bool alive(pid_t& pid, const char* what) {
        if (pid <= 0)
            return false;
        int status = 0;
        const pid_t ended = waitpid(pid, &status, WNOHANG);
        if (ended == pid || (ended < 0 && errno == ECHILD)) {
            trace("%s %d ended, status 0x%x", what, static_cast<int>(pid), status);
            pid = -1;
            return false;
        }
        return true;
    }
    // A crashed or killed deck can leave surface 1290 above iDrive's in layer 0x80000000: take it off if so.
    static void deckSurfaceOff() {
        std::string what;
        const bool ok = layer::TakeOff(layer::kLmc, 1290u, what);
        trace("deck surface 1290: %s%s", what.c_str(), ok ? "" : " (FAILED)");
    }
    virtual bool deckRunning() {
        if (alive(child_, "deck"))
            return true;
        if (deckSeen_) {
            deckSeen_ = false;
            deckSurfaceOff();
        }
        return false;
    }
    virtual bool readerRunning() { return alive(reader_, "reader"); }
    virtual bool startReader() {
        for (unsigned i = 0; i < sizeof kHomes / sizeof kHomes[0]; ++i) {
            char exe[128];
            snprintf(exe, sizeof exe, "%s/deck-most", kHomes[i]);
            if (access(exe, X_OK) != 0)
                continue;
            const char* args[] = {exe, 0};
            reader_ = launch(args, -1);
            trace("reader %s -> pid %d errno %d", exe, static_cast<int>(reader_), reader_ > 0 ? 0 : errno);
            return reader_ > 0;
        }
        return false;
    }
    virtual void stopReader() {
        if (reader_ > 0) {
            trace("reader: stop");
            kill(reader_, SIGTERM);
        }
    }
    virtual bool launchDeck() {
        for (unsigned i = 0; i < sizeof kHomes / sizeof kHomes[0]; ++i) {
            char exe[128], ui[128];
            snprintf(exe, sizeof exe, "%s/deck", kHomes[i]);
            snprintf(ui, sizeof ui, "%s/ui-px", kHomes[i]);
            if (access(exe, X_OK) != 0)
                continue;
            const char* args[32] = {exe,
                                    "run",
                                    "--ui",
                                    ui,
                                    "--ctl",
                                    "42892",
                                    "--lease",
                                    "3",
                                    "--hidden",
                                    "--log",
                                    "/dev/shmem/f36deck.log"};
            unsigned n = 11;
            char extra[512]; // <home>/deck.args: extra options, white-space separated
            char path[128];
            snprintf(path, sizeof path, "%s/deck.args", kHomes[i]);
            if (FILE* f = fopen(path, "r")) {
                const size_t len = fread(extra, 1, sizeof extra - 1, f);
                fclose(f);
                extra[len] = 0;
                for (char* s = extra; *s && n < 30;) {
                    while (*s == ' ' || *s == '\n' || *s == '\r' || *s == '\t')
                        *s++ = 0;
                    if (!*s)
                        break;
                    args[n++] = s;
                    while (*s && *s != ' ' && *s != '\n' && *s != '\r' && *s != '\t')
                        ++s;
                }
            }
            args[n] = 0;
            child_ = launch(args, -1);
            deckSeen_ = child_ > 0;
            trace("launch %s -> pid %d errno %d", exe, static_cast<int>(child_), child_ > 0 ? 0 : errno);
            return child_ > 0;
        }
        trace("launch: no deck found");
        return false;
    }
    virtual void note(const char* what, long n) { trace("%s %ld", what, n); }

    void receive() {
        char b[64];
        for (int i = 0; socket_ >= 0 && i < 16; ++i) {
            const ssize_t n = recv(socket_, b, sizeof b - 1, 0);
            if (n < 0 && errno == ECONNREFUSED)
                continue;
            if (n <= 0)
                break;
            b[n] = 0;
            if (strncmp(b, "show", 4) != 0)
                trace("<- %s", b);
            logic_.reply(b, nowMs());
        }
    }
    void schedule() {
        const unsigned wait = logic_.nextTick();
        if (!wait)
            return;
        const entry::Ms due = nowMs() + wait;
        if (timerDue_ && timerDue_ <= due)
            return;
        timerDue_ = due;
        bmw::Parcel parcel;
        parcel.writeUInt32(kKey);
        parcel.writeUInt32(++gen_);
        post(bmw::Message(0x40000003u, parcel), wait); // data update: arrives in invokeDataUpdate()
    }
    void text(unsigned model, const char* utf8) {
        unsigned short out[64];
        size_t n = 0;
        const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8);
        while (*p && n + 1 < sizeof out / sizeof out[0]) {
            unsigned c = *p++;
            if (c >= 0xe0 && p[0] && p[1]) {
                c = ((c & 0x0f) << 12) | ((p[0] & 0x3f) << 6) | (p[1] & 0x3f);
                p += 2;
            }
            out[n++] = static_cast<unsigned short>(c);
        }
        out[n] = 0;
        updateModelW(this, model, bmw::BasicString<unsigned short>(out));
    }
    void end() {
        ++gen_;
        timerDue_ = 0;
        if (socket_ >= 0) {
            send("quit");
            close(socket_);
            socket_ = -1;
        }
        if (child_ > 0) {
            kill(child_, SIGTERM);
            for (int i = 0; i < 25 && child_ > 0; ++i) {
                if (deckRunning())
                    usleep(20000);
            }
            if (child_ > 0) {
                kill(child_, SIGKILL);
                (void)waitpid(child_, 0, 0);
                child_ = -1;
            }
        }
        if (deckSeen_) {
            deckSeen_ = false;
            deckSurfaceOff();
        }
        stopReader();
        (void)readerRunning();
    }

    entry::Logic logic_;
    int socket_;
    pid_t child_, reader_;
    bool deckSeen_; // a deck was started and its end not yet handled
    unsigned gen_;
    entry::Ms timerDue_;
};

extern "C" {
PluginAppInfo pluginAppInfo = {1, "F36Entry", "owner-development", 1, create_app<Entry>, destroy_app};
}
