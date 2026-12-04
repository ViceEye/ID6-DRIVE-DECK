// SPDX-License-Identifier: GPL-3.0-or-later
// deck: the Drive Deck UI program (RmlUi + software renderer).
//
//   deck snapshots <dir>            render every page in several data scenarios to PNG
//   deck run [options]              event loop: data frames from the reader + control commands
//   deck layer-off [id [lmc]]       take surface id (default 1290) off LayerManager layer 0x80000000 (after a killed deck)
//   deck view [options]             the same loop in an SDL window (desktop builds; keys: ←/→ knob, Enter, Backspace)
//
// run/view options:
//   --ui <dir>        RML/RCSS/fonts (default ./ui-px); a prefix ending in "_" means flat file names (platform/FlatFiles.h)
//   --port <n>        frames from the reader (default 42897)   --worker <n>  signal requests to the reader (default 42898)
//   --ctl <n>         text commands: left/right/press/back/option/settings/show/hide/snap <png>/stats/quit (default 42892);
//                     press, back, settings, show and hide are answered with "<verb> <level>" (level: DeckApp::Level())
//   --lease <s>       (run) hide the window when no command came for s seconds (the entry plugin repeats "show" while
//                     its page is open); also refuse to start when the control port is taken
//   --sink screen|null   (run) QNX Screen window or none (default: screen on QNX, null elsewhere)
//   --window x,y,w,h  Screen window rectangle (default 0,56,1280,424: full width under the iDrive title bar)
//   --id <s>          Screen window id (default 1290)
//   --z <n>           z-order (default 2000)   --hidden  start hidden   --log <file>  log file   --stats  per-frame stats
//   --speed kmh|mph   initial speed unit (default kmh); switchable in the settings
//   --seconds <n>     (run) exit after n seconds and print the stats
#include "app/DeckApp.h"
#include "app/DemoFeed.h"
#include "app/Signals.h"
#include "platform/CrashGuard.h"
#include "platform/FlatFiles.h"
#include "platform/LayerOrder.h"
#include "platform/Sink.h"
#include "platform/SystemInterface.h"
#include "render/ImageIO.h"
#include "render/SoftRenderer.h"
#include <RmlUi/Core.h>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <string>
#include <sys/resource.h>
#include <sys/stat.h>
#ifdef DECK_HAVE_SDL
#include <SDL.h>
#include <arpa/inet.h>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <netinet/in.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#endif

using namespace deck;

namespace {

struct Options {
    std::string ui = "ui-px";
    int port = DECK_PLUGIN_PORT, worker = DECK_WORKER_PORT, ctl = 42892;
    std::string sink;
    int wx = 0, wy = 56, ww = 1280, wh = 424;
    double lease = 0;
    std::string id = "1290";
    int z = 2000;
    bool hidden = false, stats = false;
    std::string log;
    std::string demo; // --demo (view): built-in data feed, drive|idle|cold|static
    double seconds = 0;
    std::string feed; // --feed (run): demo frames over a pipe (static|drive|cold), for systems without a network stack
    double hz = 10;
    bool mph = false;
    bool serial_png = false; // --serial-png (snapshots): also print each PNG as base64 on stdout
};

volatile sig_atomic_t g_quit = 0;
void OnSignal(int) {
    g_quit = 1;
}

struct Runtime {
    SystemInterface system;
    FlatFileInterface files;
    std::unique_ptr<SoftRenderer> renderer;
    DeckApp app;
    FILE* log = nullptr;

    bool Start(const Options& o, int w, int h) {
        if (!o.log.empty()) {
            log = fopen(o.log.c_str(), "a");
            system.SetLogFile(log);
        }
        renderer.reset(new SoftRenderer(w, h));
        if (!o.ui.empty() && o.ui.back() == '_') {
            FlatPrefix() = o.ui;
            Rml::SetFileInterface(&files);
        }
        Rml::SetSystemInterface(&system);
        Rml::SetRenderInterface(renderer.get());
        if (!Rml::Initialise())
            return false;
        if (!app.Init(*renderer, w, h, o.ui)) {
            fprintf(stderr, "UI init failed (ui dir: %s)\n", o.ui.c_str());
            return false;
        }
        app.SetSpeedUnit(o.mph);
        return true;
    }
    void Stop() {
        app.Shutdown();
        Rml::Shutdown();
        if (log)
            fclose(log);
    }
    FILE* Out() { return log ? log : stderr; }
};

double CpuSeconds() {
    rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec * 1e-6 + ru.ru_stime.tv_sec + ru.ru_stime.tv_usec * 1e-6;
}

bool SavePng(const SoftRenderer& r, const std::string& path) {
    const Framebuffer& fb = r.GetFramebuffer();
    return WritePng(path, fb.px.data(), fb.width, fb.height, fb.width);
}

void LoadScenario(DeckApp& app, DemoMode mode, double t, double now) {
    deck_frame f;
    FillDemoFrame(f, t, (uint64_t)(now * 1000), mode, 1);
    app.ApplyFrame(f, now);
}

// "@@PNG <name> <chunk>" lines; scripts/qnx-sim.sh joins and decodes them.
void PrintBase64(const std::string& path, const std::string& name) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f)
        return;
    static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string line;
    unsigned char in[3];
    size_t n;
    while ((n = fread(in, 1, 3, f)) > 0) {
        const unsigned v = (in[0] << 16) | ((n > 1 ? in[1] : 0) << 8) | (n > 2 ? in[2] : 0);
        line += T[(v >> 18) & 63];
        line += T[(v >> 12) & 63];
        line += n > 1 ? T[(v >> 6) & 63] : '=';
        line += n > 2 ? T[v & 63] : '=';
        if (line.size() >= 960) {
            printf("@@PNG %s %s\n", name.c_str(), line.c_str());
            line.clear();
        }
    }
    if (!line.empty())
        printf("@@PNG %s %s\n", name.c_str(), line.c_str());
    printf("@@PNG-END %s\n", name.c_str());
    fflush(stdout);
    fclose(f);
}

uint64_t FrameHash(const Framebuffer& fb) {
    uint64_t h = 1469598103934665603ull;
    const unsigned char* p = (const unsigned char*)fb.px.data();
    for (size_t i = 0; i < fb.px.size() * 4; i++)
        h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

// The design's reference states, reached through knob commands. Each line ends with a framebuffer hash, so runs on
// different platforms can be compared pixel for pixel.
int Snapshots(const Options& o, const std::string& dir) {
    mkdir(dir.c_str(), 0755);
    Runtime rt;
    if (!rt.Start(o, o.ww, o.wh))
        return 1;
    DeckApp& app = rt.app;
    int written = 0, expected = 0;
    const double now = 100000.0; // fixed clock: identical output on every machine
    auto shot = [&](const std::string& name) {
        expected++;
        app.Frame(now);
        const std::string path = dir + "/" + name + ".png";
        if (SavePng(*rt.renderer, path))
            written++;
        const FrameStats& s = rt.renderer->GetStats();
        printf("%-22s items=%3d rects=%d px=%7lld raster=%6.2f ms hash=%016llx\n", name.c_str(), s.items,
               s.damage_rects, s.damage_px, s.raster_ms, (unsigned long long)FrameHash(rt.renderer->GetFramebuffer()));
        if (o.serial_png)
            PrintBase64(path, name);
    };
    auto feed = [&](DemoMode m, int n) {
        for (int i = 0; i < n; i++)
            LoadScenario(app, m, i * 0.4, now - n + 1 + i);
    };
    auto clear = [&]() {
        for (int i = 0; i < kSignalCount; i++)
            app.ClearValue(i);
    };
    feed(DemoMode::Drive, 12);
    app.SetValue(DECK_S_transT, 78, now);
    shot("01-overview-warm");
    app.SetPage(DeckApp::kEngine);
    app.SetFocus(6);
    shot("02-engine");
    app.SetPage(DeckApp::kFuel);
    app.SetFocus(2);
    shot("03-fuel");
    app.SetPage(DeckApp::kDynamics);
    app.SetFocus(3);
    shot("04-dynamics");
    app.SetPage(DeckApp::kDiagnostics);
    app.SetFocus(5);
    shot("05-diagnostics");
    app.SetPage(DeckApp::kOverview);
    app.SetFocus(9);
    app.Command(Cmd::Press);
    shot("06-detail-rpm");
    app.Command(Cmd::Back);
    app.Command(Cmd::Option);
    for (int i = 0; i < 3; i++)
        app.Command(Cmd::RotateRight);
    shot("07-settings");
    app.Command(Cmd::Press);
    shot("08-pick-arc");
    app.Command(Cmd::Back);
    app.Command(Cmd::Back);
    app.SetFocus(9);
    app.SetValue(DECK_S_oilT, 128, now);
    app.SetValue(DECK_S_coolant, 119, now);
    app.SetValue(DECK_S_boost, 1.32, now);
    app.SetValue(DECK_S_rpm, 6650, now);
    shot("09-overview-warn");
    clear();
    app.SetFocus(0);
    feed(DemoMode::Cold, 3);
    shot("10-overview-cold");
    clear();
    shot("11-overview-nodata");
    printf("%d snapshots in %s, textures alive=%zu created=%llu, unsupported=%d\n", written, dir.c_str(),
           rt.renderer->TextureCount(), (unsigned long long)rt.renderer->TexturesCreated(),
           rt.renderer->UsedUnsupportedFeature());
    rt.Stop();
    return written == expected ? 0 : 1;
}

// Writes demo frames into a pipe from a second thread: the same frames deck-feed sends over UDP. Its CPU time is
// included in the stats.
struct PipeFeeder {
    pthread_t thread{};
    bool running = false;
    int fds[2] = {-1, -1};
    DemoMode mode = DemoMode::Static;
    double hz = 10, seconds = 0;
    static void* Main(void* arg) {
        PipeFeeder* f = (PipeFeeder*)arg;
        const double t0 = MonotonicSeconds();
        for (uint32_t seq = 1;; seq++) {
            const double now = MonotonicSeconds();
            if (now - t0 >= f->seconds)
                break;
            deck_frame fr;
            FillDemoFrame(fr, now - t0, (uint64_t)(now * 1000), f->mode, seq);
            if (write(f->fds[1], &fr, sizeof fr) != (ssize_t)sizeof fr)
                break;
            timespec ts;
            const double d = 1.0 / f->hz;
            ts.tv_sec = (time_t)d;
            ts.tv_nsec = (long)((d - (double)ts.tv_sec) * 1e9);
            nanosleep(&ts, nullptr);
        }
        return nullptr;
    }
    int Start(const std::string& m, double rate, double secs) {
        mode = m == "drive" ? DemoMode::Drive : m == "cold" ? DemoMode::Cold : DemoMode::Static;
        hz = rate > 0 ? rate : 10;
        seconds = secs;
        if (pipe(fds) != 0)
            return -1;
        fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL, 0) | O_NONBLOCK);
        running = pthread_create(&thread, nullptr, Main, this) == 0;
        return running ? fds[0] : -1;
    }
    ~PipeFeeder() {
        if (running) {
            close(fds[1]); // the writer's next write fails, or it stops at its deadline
            pthread_join(thread, nullptr);
        }
    }
};

struct LoopStats {
    long wakeups = 0, frames = 0, presents = 0, data_frames = 0, commands = 0;
    long long damage_px = 0;
    double raster_ms = 0;
    double steady_t = 0, steady_cpu = -1; // from the first frame on, excluding start-up
};

void PrintStats(FILE* out, const LoopStats& s, double t0, double cpu0) {
    const double now = MonotonicSeconds(), cpu_now = CpuSeconds();
    const double wall = now - t0, cpu = cpu_now - cpu0;
    fprintf(out,
            "[stats] %.1f s: wakeups=%ld data=%ld cmds=%ld frames=%ld presents=%ld damage=%lld px raster=%.1f ms "
            "cpu=%.3f s (%.3f%%)\n",
            wall, s.wakeups, s.data_frames, s.commands, s.frames, s.presents, s.damage_px, s.raster_ms, cpu,
            wall > 0 ? 100 * cpu / wall : 0);
    if (s.steady_cpu >= 0 && now > s.steady_t)
        fprintf(out, "[stats] after the first frame: %.1f s, cpu=%.3f s (%.3f%%)\n", now - s.steady_t,
                cpu_now - s.steady_cpu, 100 * (cpu_now - s.steady_cpu) / (now - s.steady_t));
    fflush(out);
}

int Run(const Options& o) {
    Runtime rt;
    if (!rt.Start(o, o.ww, o.wh))
        return 1;
    DeckApp& app = rt.app;
    FILE* out = rt.Out();

    std::unique_ptr<Sink> sink;
    std::string kind = o.sink;
#ifdef __QNX__
    if (kind.empty())
        kind = "screen";
    if (kind == "screen") {
        ScreenOptions so;
        so.x = o.wx;
        so.y = o.wy;
        so.w = o.ww;
        so.h = o.wh;
        so.zorder = o.z;
        so.id_string = o.id.c_str();
        sink.reset(CreateQnxScreenSink(so));
        if (!sink) {
            fprintf(out, "QNX Screen sink failed\n");
            return 1;
        }
    }
#endif
    if (!sink)
        sink.reset(new NullSink);

    DataSource data;
    ControlPort ctl;
    PipeFeeder feeder;
    if (!o.feed.empty()) {
        const int rd = feeder.Start(o.feed, o.hz, o.seconds > 0 ? o.seconds + 1 : 1e9);
        if (rd < 0)
            fprintf(out, "warning: pipe feeder did not start\n");
        else
            data.AttachFd(rd);
    } else if (!data.Open(o.port, o.worker))
        fprintf(out, "warning: cannot bind UDP %d (data)\n", o.port);
    if (!ctl.Open(o.ctl)) {
        fprintf(out, "%s: cannot bind UDP %d (control)\n", o.lease > 0 ? "error" : "warning", o.ctl);
        fflush(out);
        if (o.lease > 0) // another deck is running; two windows with one id would conflict
        {
            sink.reset();
            rt.Stop();
            return 1;
        }
    }
    double last_cmd = MonotonicSeconds();
    if (o.hidden)
        app.Command(Cmd::Hide);
    sink->SetVisible(app.Visible());

    signal(SIGINT, OnSignal);
    signal(SIGTERM, OnSignal);
    LoopStats st;
    const double t0 = MonotonicSeconds(), cpu0 = CpuSeconds();
    uint32_t sent_want = 0xffffffffu, sent_serial = 0;
    double want_at = -1;
    uint32_t last_seq = 0;
    fprintf(out, "deck: running %dx%d, data %d, control %d\n", o.ww, o.wh, o.port, o.ctl);
    fflush(out);

    while (!g_quit) {
        const double now0 = MonotonicSeconds();
        const double wake = app.NextWake(now0);
        int timeout_ms = -1;
        double until = std::min(wake, sink->NextWake(now0));
        if (o.seconds > 0) {
            const double left = t0 + o.seconds - now0;
            if (left <= 0)
                break;
            until = std::min(until, left);
        }
        if (o.lease > 0 && app.Visible())
            until = std::min(until, std::max(0.0, last_cmd + o.lease - now0) + 0.001);
        if (std::isfinite(until))
            timeout_ms = (int)std::min(3600000.0, std::ceil(until * 1000.0));
        pollfd fds[2] = {{data.Fd(), POLLIN, 0}, {ctl.Fd(), POLLIN, 0}};
        const int n = poll(fds, 2, timeout_ms);
        if (n < 0 && errno != EINTR)
            break;
        st.wakeups++;
        const double now = MonotonicSeconds();
        sink->Tick(now);

        if (data.Fd() >= 0 && (fds[0].revents & POLLIN)) {
            deck_frame f;
            if (data.Drain(f)) {
                st.data_frames++;
                // f.wanted is the request the reader is serving. Resend ours (at most twice a second) when it differs or
                // the reader restarted (seq went back).
                if ((f.wanted != app.WantedSignals() || f.seq < last_seq) && now - want_at > 0.5)
                    sent_want = ~app.WantedSignals();
                last_seq = f.seq;
                app.ApplyFrame(f, now);
            }
        }
        if (ctl.Fd() >= 0 && (fds[1].revents & POLLIN)) {
            std::string arg;
            for (Cmd c; (c = ctl.Next(arg)) != Cmd::None;) {
                st.commands++;
                last_cmd = now;
                if (c == Cmd::Quit)
                    g_quit = 1;
                else if (c == Cmd::Stats)
                    PrintStats(out, st, t0, cpu0);
                else if (c == Cmd::Snapshot)
                    SavePng(*rt.renderer, arg.empty() ? "/dev/shmem/deck.png" : arg);
                else {
                    const bool was = app.Visible();
                    app.Command(c);
                    if (was != app.Visible())
                        sink->SetVisible(app.Visible());
                    if (o.stats && c != Cmd::Show) {
                        fprintf(out, "[cmd] %d page=%d focus=%d level=%d visible=%d\n", (int)c, app.Page(), app.Focus(),
                                app.Level(), app.Visible());
                        fflush(out);
                    }
                    const char* verb = c == Cmd::Show       ? "show"
                                       : c == Cmd::Hide     ? "hide"
                                       : c == Cmd::Back     ? "back"
                                       : c == Cmd::Press    ? "press"
                                       : c == Cmd::Settings ? "settings"
                                                            : nullptr;
                    if (verb) {
                        char text[16];
                        snprintf(text, sizeof text, "%s %d", verb, app.Level());
                        ctl.Reply(text);
                    }
                }
            }
        }
        if (o.lease > 0 && app.Visible() && now - last_cmd >= o.lease) {
            fprintf(out, "deck: no word from the entry plugin for %.1f s, hiding\n", now - last_cmd);
            fflush(out);
            app.Command(Cmd::Hide);
            sink->SetVisible(false);
        }
        app.Tick(now);
        if (app.NextWake(now) <= 0.0) {
            const std::vector<IRect>& dmg = app.Frame(now);
            st.frames++;
            if (st.steady_cpu < 0) {
                st.steady_t = MonotonicSeconds();
                st.steady_cpu = CpuSeconds();
            }
            if (!dmg.empty()) {
                sink->Present(rt.renderer->GetFramebuffer(), dmg);
                st.presents++;
                st.damage_px += rt.renderer->GetStats().damage_px;
                st.raster_ms += rt.renderer->GetStats().raster_ms;
            }
            if (o.stats) {
                const FrameStats& s = rt.renderer->GetStats();
                fprintf(out, "[frame] items=%d rects=%d px=%lld raster=%.2f ms%s\n", s.items, s.damage_rects,
                        s.damage_px, s.raster_ms, dmg.empty() ? " (unchanged, not presented)" : "");
            }
        }
        const uint32_t want = app.WantedSignals();
        if (want != sent_want || app.CodesSerial() != sent_serial) {
            data.SendWant(want, app.CodesSerial());
            sent_want = want;
            want_at = now;
            sent_serial = app.CodesSerial();
        }
    }
    PrintStats(out, st, t0, cpu0);
    sink.reset();
    rt.Stop();
    return 0;
}

#ifdef DECK_HAVE_SDL
#include "platform/ViewerSdl.inl"
#endif

bool ParseOptions(int argc, char** argv, int first, Options& o) {
    for (int i = first; i < argc; i++) {
        const std::string a = argv[i];
        auto next = [&]() -> const char* {
            return i + 1 < argc ? argv[++i] : "";
        };
        if (a == "--ui")
            o.ui = next();
        else if (a == "--speed") {
            const std::string u = next();
            if (u != "kmh" && u != "mph")
                return false;
            o.mph = u == "mph";
        } else if (a == "--port")
            o.port = atoi(next());
        else if (a == "--worker")
            o.worker = atoi(next());
        else if (a == "--ctl")
            o.ctl = atoi(next());
        else if (a == "--sink")
            o.sink = next();
        else if (a == "--window") {
            if (sscanf(next(), "%d,%d,%d,%d", &o.wx, &o.wy, &o.ww, &o.wh) != 4)
                return false;
        } else if (a == "--id")
            o.id = next();
        else if (a == "--z")
            o.z = atoi(next());
        else if (a == "--hidden")
            o.hidden = true;
        else if (a == "--stats")
            o.stats = true;
        else if (a == "--log")
            o.log = next();
        else if (a == "--demo")
            o.demo = next();
        else if (a == "--seconds")
            o.seconds = atof(next());
        else if (a == "--serial-png")
            o.serial_png = true;
        else if (a == "--lease")
            o.lease = atof(next());
        else if (a == "--feed")
            o.feed = next();
        else if (a == "--hz")
            o.hz = atof(next());
        else {
            fprintf(stderr, "unknown option %s\n", a.c_str());
            return false;
        }
    }
    return !o.ui.empty();
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: deck snapshots <dir> | run [options] | view [options] | layer-off [id]\n");
        return 2;
    }
    InstallCrashGuard();
    const std::string mode = argv[1];
    if (mode == "layer-off") {
        const unsigned id = argc > 2 ? (unsigned)strtoul(argv[2], nullptr, 10) : 1290u;
        const char* lmc = argc > 3 ? argv[3] : layer::kLmc;
        std::string what;
        const bool ok = id != 0 && layer::TakeOff(lmc, id, what);
        printf("layer-off %u: %s\n", id, what.c_str());
        return ok ? 0 : 1;
    }
    Options o;
    if (mode == "snapshots") {
        if (argc < 3 || !ParseOptions(argc, argv, 3, o))
            return 2;
        return Snapshots(o, argv[2]);
    }
    if (!ParseOptions(argc, argv, 2, o))
        return 2;
    if (mode == "run")
        return Run(o);
#ifdef DECK_HAVE_SDL
    if (mode == "view")
        return View(o);
#endif
    fprintf(stderr, "unknown mode %s\n", mode.c_str());
    return 2;
}
