// SPDX-License-Identifier: GPL-3.0-or-later
// deck-feed: sends simulated reader frames (deck_frame) to deck over UDP.
//   deck-feed [--mode drive|idle|cold|static] [--hz 5] [--port 42897] [--seconds 0=forever]
// "static" repeats the same values with new sample stamps; deck should not redraw.
#include "app/DemoFeed.h"
#include <arpa/inet.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <netinet/in.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static double Now() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

int main(int argc, char** argv) {
    deck::DemoMode mode = deck::DemoMode::Drive;
    double hz = 5, seconds = 0;
    int port = DECK_PLUGIN_PORT;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--mode"))
            mode = !strcmp(argv[i + 1], "idle")     ? deck::DemoMode::Idle
                   : !strcmp(argv[i + 1], "cold")   ? deck::DemoMode::Cold
                   : !strcmp(argv[i + 1], "static") ? deck::DemoMode::Static
                                                    : deck::DemoMode::Drive;
        else if (!strcmp(argv[i], "--hz"))
            hz = atof(argv[i + 1]);
        else if (!strcmp(argv[i], "--port"))
            port = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--seconds"))
            seconds = atof(argv[i + 1]);
    }
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const double t0 = Now();
    unsigned long sent = 0;
    for (uint32_t seq = 1;; seq++) {
        const double now = Now();
        if (seconds > 0 && now - t0 >= seconds)
            break;
        deck_frame f;
        deck::FillDemoFrame(f, now - t0, (uint64_t)(now * 1000), mode, seq);
        if (sendto(fd, &f, sizeof f, 0, (sockaddr*)&a, sizeof a) == (ssize_t)sizeof f)
            sent++;
        usleep((useconds_t)(1e6 / hz));
    }
    printf("deck-feed: %lu frames sent\n", sent);
    close(fd);
    return 0;
}
