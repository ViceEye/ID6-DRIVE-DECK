// SPDX-License-Identifier: GPL-3.0-or-later
// Desktop viewer: the deck in an SDL window, with the same renderer and damage path as on the car.
// Included into main.cpp (uses its Runtime and Options).

Uint32 g_wake_event = 0;

int View(const Options& o) {
    Runtime rt;
    if (!rt.Start(o, o.ww, o.wh))
        return 1;
    DeckApp& app = rt.app;
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window* win = SDL_CreateWindow("F36 Drive Deck (RmlUi soft renderer)", SDL_WINDOWPOS_CENTERED,
                                       SDL_WINDOWPOS_CENTERED, o.ww, o.wh, 0);
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, o.ww, o.wh);
    g_wake_event = SDL_RegisterEvents(1);

    DataSource data;
    ControlPort ctl;
    data.Open(o.port, o.worker);
    ctl.Open(o.ctl);

    // Wakes the SDL loop when a socket is readable, then waits until the main thread has drained it.
    std::mutex mu;
    std::condition_variable cv;
    bool pending = false;
    std::atomic<bool> stop{false};
    std::thread watcher([&] {
        while (!stop) {
            pollfd fds[2] = {{data.Fd(), POLLIN, 0}, {ctl.Fd(), POLLIN, 0}};
            if (poll(fds, 2, 500) <= 0)
                continue;
            std::unique_lock<std::mutex> lk(mu);
            pending = true;
            SDL_Event e;
            SDL_zero(e);
            e.type = g_wake_event;
            SDL_PushEvent(&e);
            cv.wait(lk, [&] { return !pending || stop; });
        }
    });

    // --demo: a thread sends frames over UDP, as the worker does.
    std::thread feeder;
    if (!o.demo.empty()) {
        const DemoMode m = o.demo == "idle"     ? DemoMode::Idle
                           : o.demo == "cold"   ? DemoMode::Cold
                           : o.demo == "static" ? DemoMode::Static
                                                : DemoMode::Drive;
        feeder = std::thread([&, m] {
            int fd = socket(AF_INET, SOCK_DGRAM, 0);
            sockaddr_in a{};
            a.sin_family = AF_INET;
            a.sin_port = htons((uint16_t)o.port);
            a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            const double t0 = MonotonicSeconds();
            for (uint32_t seq = 1; !stop; seq++) {
                deck_frame f;
                const double now = MonotonicSeconds();
                FillDemoFrame(f, now - t0, (uint64_t)(now * 1000), m, seq);
                sendto(fd, &f, sizeof f, 0, (sockaddr*)&a, sizeof a);
                usleep(200000);
            }
            close(fd);
        });
    }

    bool quit = false;
    int shots = 0;
    while (!quit) {
        const double wake = app.NextWake(MonotonicSeconds());
        const int timeout = std::isfinite(wake) ? (int)std::min(3600000.0, std::ceil(wake * 1000)) : -1;
        SDL_Event e;
        bool got = timeout < 0 ? SDL_WaitEvent(&e) : SDL_WaitEventTimeout(&e, timeout);
        const double now = MonotonicSeconds();
        while (got) {
            if (e.type == SDL_QUIT)
                quit = true;
            else if (e.type == SDL_KEYDOWN) {
                switch (e.key.keysym.sym) {
                case SDLK_LEFT:
                case SDLK_UP:
                    app.Command(Cmd::RotateLeft);
                    break;
                case SDLK_RIGHT:
                case SDLK_DOWN:
                    app.Command(Cmd::RotateRight);
                    break;
                case SDLK_RETURN:
                case SDLK_SPACE:
                    app.Command(Cmd::Press);
                    break;
                case SDLK_BACKSPACE:
                case SDLK_ESCAPE:
                    app.Command(Cmd::Back);
                    break;
                case SDLK_o:
                    app.Command(Cmd::Option);
                    break;
                case SDLK_s: {
                    const std::string path = "build/view-" + std::to_string(++shots) + ".png";
                    SavePng(*rt.renderer, path);
                    fprintf(stderr, "saved %s\n", path.c_str());
                    break;
                }
                default:
                    break;
                }
            } else if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_EXPOSED) {
                SDL_RenderCopy(ren, tex, nullptr, nullptr);
                SDL_RenderPresent(ren);
            } else if (e.type == g_wake_event) {
                deck_frame f;
                if (data.Drain(f))
                    app.ApplyFrame(f, now);
                std::string arg;
                for (Cmd c; (c = ctl.Next(arg)) != Cmd::None;) {
                    if (c == Cmd::Quit)
                        quit = true;
                    else if (c == Cmd::Snapshot)
                        SavePng(*rt.renderer, arg.empty() ? "build/view-ctl.png" : arg);
                    else
                        app.Command(c);
                }
                std::lock_guard<std::mutex> lk(mu);
                pending = false;
                cv.notify_all();
            }
            got = SDL_PollEvent(&e);
        }
        app.Tick(now);
        if (app.NextWake(now) <= 0.0) {
            const std::vector<IRect>& dmg = app.Frame(now);
            if (!dmg.empty()) {
                const Framebuffer& fb = rt.renderer->GetFramebuffer();
                for (const IRect& r : dmg) {
                    SDL_Rect sr{r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0};
                    SDL_UpdateTexture(tex, &sr, &fb.px[(size_t)r.y0 * fb.width + r.x0], fb.width * 4);
                }
                SDL_RenderCopy(ren, tex, nullptr, nullptr);
                SDL_RenderPresent(ren);
                if (o.stats) {
                    const FrameStats& s = rt.renderer->GetStats();
                    fprintf(stderr, "[frame] items=%d rects=%d px=%lld raster=%.2f ms\n", s.items, s.damage_rects,
                            s.damage_px, s.raster_ms);
                }
            }
        }
        data.SendWant(app.WantedSignals(), app.CodesSerial());
    }
    stop = true;
    {
        std::lock_guard<std::mutex> lk(mu);
        cv.notify_all();
    }
    watcher.join();
    if (feeder.joinable())
        feeder.join();
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    rt.Stop();
    return 0;
}
