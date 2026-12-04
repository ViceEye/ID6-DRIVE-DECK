// SPDX-License-Identifier: GPL-3.0-or-later
// No process of ours may leave a core dump on the head unit: a fatal signal writes one line to stderr and _exit()s
// (async-signal-safe calls only), and the core size limit is 0 as well.
#pragma once
#include <signal.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

namespace deck {

inline void CrashGuardHandler(int sig) {
    char msg[64] = "deck: fatal signal ";
    size_t n = strlen(msg);
    if (sig >= 10)
        msg[n++] = char('0' + sig / 10);
    msg[n++] = char('0' + sig % 10);
    msg[n++] = '\n';
    (void)!write(2, msg, n);
    _exit(128 + sig);
}

inline void InstallCrashGuard() {
    rlimit rl;
    rl.rlim_cur = 0;
    rl.rlim_max = 0;
    setrlimit(RLIMIT_CORE, &rl);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = CrashGuardHandler;
    sigemptyset(&sa.sa_mask);
    const int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGSYS};
    for (int s : sigs)
        sigaction(s, &sa, nullptr);
}

} // namespace deck
