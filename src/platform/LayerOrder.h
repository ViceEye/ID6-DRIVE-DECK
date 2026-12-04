// SPDX-License-Identifier: GPL-3.0-or-later
// Puts our window on the head unit's screen through LayerManagerControl, and takes it off again.
//
// A Screen window whose id string is a number gets a LayerManager surface of that number, created with visibility 0,
// destination region 0,0 and on no layer. Layer 0x80000000 holds iDrive's surface 256; the FIRST surface in a layer's
// render order is drawn on top.
//
//   shown : source region 0 0 w h, destination region x y w h, visibility 1, render order = ours first, then the rest
//   hidden: visibility 0, render order = the rest, each in its place
//
// Only our own id is ever added to or removed from the order.
// Must stay C++98: the entry plugin (gnu++98) includes it.
#pragma once
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char** environ;

namespace layer {

static const char* const kLmc = "/opt/sys/bin/LayerManagerControl";
static const char* const kLayer = "0x80000000";

// s[from, to), clamped; to = npos: to the end. Not substr(): the entry plugin links against iDrive's libstdc++,
// which lacks __throw_out_of_range_fmt.
inline std::string Slice(const std::string& s, size_t from, size_t to) {
    if (from > s.size())
        from = s.size();
    if (to == std::string::npos || to > s.size())
        to = s.size();
    return to > from ? std::string(s.begin() + (long)from, s.begin() + (long)to) : std::string();
}

// Ids in a "get layer" dump's "- surface render order: 1290(0x50a), 256(0x100), " line; ok = false without that line.
inline std::vector<unsigned> ParseOrder(const std::string& dump, bool& ok) {
    std::vector<unsigned> ids;
    const char* key = "surface render order:";
    const size_t at = dump.find(key);
    ok = at != std::string::npos;
    if (!ok)
        return ids;
    size_t i = at + strlen(key);
    const size_t end = dump.find('\n', i);
    const std::string line = Slice(dump, i, end);
    for (size_t k = 0; k < line.size();) {
        if (line[k] >= '0' && line[k] <= '9') {
            char* stop = 0;
            const unsigned long v = strtoul(line.c_str() + k, &stop, 10);
            ids.push_back((unsigned)v);
            k = (size_t)(stop - line.c_str());
            const size_t close = line.find(')', k);
            if (k < line.size() && line[k] == '(' && close != std::string::npos)
                k = close + 1;
        } else
            k++;
    }
    return ids;
}

inline std::vector<unsigned> Without(const std::vector<unsigned>& order, unsigned id) {
    std::vector<unsigned> r;
    for (size_t i = 0; i < order.size(); i++)
        if (order[i] != id)
            r.push_back(order[i]);
    return r;
}

inline std::vector<unsigned> OnTop(const std::vector<unsigned>& order, unsigned id) {
    std::vector<unsigned> r(1, id);
    const std::vector<unsigned> rest = Without(order, id);
    r.insert(r.end(), rest.begin(), rest.end());
    return r;
}

// "0x50a,0x100", the list "set layer <id> render order <list>" takes.
inline std::string Format(const std::vector<unsigned>& order) {
    std::string s;
    char b[16];
    for (size_t i = 0; i < order.size(); i++) {
        snprintf(b, sizeof b, "%s0x%x", i ? "," : "", order[i]);
        s += b;
    }
    return s;
}

// Value of one field in a "get surface" dump, e.g. Field(d, "visibility:") -> "1".
inline std::string Field(const std::string& dump, const char* key) {
    const size_t at = dump.find(key);
    if (at == std::string::npos)
        return std::string();
    size_t i = at + strlen(key);
    while (i < dump.size() && dump[i] == ' ')
        i++;
    const size_t end = dump.find('\n', i);
    std::string v = Slice(dump, i, end);
    while (!v.empty() && (v[v.size() - 1] == ' ' || v[v.size() - 1] == '\r'))
        v.erase(v.size() - 1);
    return v;
}

// Runs LayerManagerControl; returns its exit status, -1 if it did not start or exit normally.
// stdout and stderr go to *out, or to /dev/null when out is null.
inline int Run(const char* lmc, const std::vector<std::string>& args, std::string* out) {
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(lmc));
    for (size_t i = 0; i < args.size(); i++)
        argv.push_back(const_cast<char*>(args[i].c_str()));
    argv.push_back(0);
    int fds[2] = {-1, -1};
    if (out && pipe(fds) != 0)
        return -1;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    const int null = open("/dev/null", O_WRONLY);
    const int sink = out ? fds[1] : null;
    if (sink >= 0) {
        posix_spawn_file_actions_adddup2(&fa, sink, 1);
        posix_spawn_file_actions_adddup2(&fa, sink, 2);
    }
    if (out)
        posix_spawn_file_actions_addclose(&fa, fds[0]);
    pid_t pid = -1;
    const int rc = posix_spawn(&pid, lmc, &fa, 0, &argv[0], environ);
    posix_spawn_file_actions_destroy(&fa);
    if (null >= 0)
        close(null);
    if (out) {
        close(fds[1]);
        if (rc == 0) {
            char b[512];
            ssize_t n;
            while ((n = read(fds[0], b, sizeof b)) > 0 || (n < 0 && errno == EINTR))
                if (n > 0)
                    out->append(b, (size_t)n);
        }
        close(fds[0]);
    }
    if (rc != 0)
        return -1;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

inline std::vector<std::string> Args(const char* a, const char* b = 0, const char* c = 0, const char* d = 0,
                                     const char* e = 0, const char* f = 0, const char* g = 0, const char* h = 0,
                                     const char* i = 0) {
    const char* all[] = {a, b, c, d, e, f, g, h, i};
    std::vector<std::string> v;
    for (size_t k = 0; k < sizeof all / sizeof all[0] && all[k]; k++)
        v.push_back(all[k]);
    return v;
}

inline bool ReadOrder(const char* lmc, std::vector<unsigned>& order) {
    std::string dump;
    Run(lmc, Args("get", "layer", kLayer), &dump);
    bool ok = false;
    order = ParseOrder(dump, ok);
    return ok;
}

inline bool WriteOrder(const char* lmc, const std::vector<unsigned>& order) {
    const std::string list = Format(order);
    Run(lmc, Args("set", "layer", kLayer, "render", "order", list.c_str()), 0);
    std::vector<unsigned> back;
    return ReadOrder(lmc, back) && back == order;
}

// Hides surface `id` and takes it off the layer. Returns false only when the layer could not be read or written;
// not being on it is success. `what` gets a line for the log.
inline bool TakeOff(const char* lmc, unsigned id, std::string& what) {
    char sid[16];
    snprintf(sid, sizeof sid, "%u", id);
    Run(lmc, Args("set", "surface", sid, "visibility", "0"), 0);
    std::vector<unsigned> order;
    if (!ReadOrder(lmc, order)) {
        what = "layer 0x80000000 not readable";
        return false;
    }
    const std::vector<unsigned> rest = Without(order, id);
    if (rest == order) {
        what = "not on layer 0x80000000 (order " + Format(order) + ")";
        return true;
    }
    const bool ok = WriteOrder(lmc, rest);
    what =
        std::string(ok ? "taken off layer 0x80000000, order now " : "COULD NOT take it off layer 0x80000000, wanted ") +
        Format(rest);
    return ok;
}

// Panel size from iDrive's surface 256 ("original size: x=1280, y=480"); false, w and h untouched, when unreadable or implausible.
inline bool PanelSize(const char* lmc, int& w, int& h) {
    std::string dump;
    Run(lmc, Args("get", "surface", "256"), &dump);
    const std::string v = Field(dump, "original size:");
    int x = 0, y = 0;
    if (sscanf(v.c_str(), "x=%d, y=%d", &x, &y) != 2 || x < 640 || x > 4096 || y < 240 || y > 2048)
        return false;
    w = x;
    h = y;
    return true;
}

// Sets regions and visibility of surface `id`, then puts it first in the layer's order. Returns true when reading
// back shows it visible and the order as wanted. `what` gets a line for the log.
inline bool PutOn(const char* lmc, unsigned id, int x, int y, int w, int h, std::string& what) {
    char sid[16], sx[16], sy[16], sw[16], sh[16];
    snprintf(sid, sizeof sid, "%u", id);
    snprintf(sx, sizeof sx, "%d", x);
    snprintf(sy, sizeof sy, "%d", y);
    snprintf(sw, sizeof sw, "%d", w);
    snprintf(sh, sizeof sh, "%d", h);
    std::string surf;
    Run(lmc, Args("get", "surface", sid), &surf);
    if (surf.find("original size") == std::string::npos) {
        what = "surface not there yet";
        return false;
    }
    Run(lmc, Args("set", "surface", sid, "source", "region", "0", "0", sw, sh), 0);
    Run(lmc, Args("set", "surface", sid, "destination", "region", sx, sy, sw, sh), 0);
    Run(lmc, Args("set", "surface", sid, "visibility", "1"), 0);
    std::vector<unsigned> order;
    if (!ReadOrder(lmc, order)) {
        what = "layer 0x80000000 not readable";
        return false;
    }
    const std::vector<unsigned> want = OnTop(order, id);
    const bool placed = want == order || WriteOrder(lmc, want);
    surf.clear();
    Run(lmc, Args("get", "surface", sid), &surf);
    const std::string vis = Field(surf, "visibility:");
    what = "visibility " + vis + ", destination " + Field(surf, "destination region:") + ", order " +
           (placed ? Format(want) : std::string("NOT TAKEN (wanted ") + Format(want) + ")") + ", " +
           Field(surf, "counters:");
    return placed && vis == "1";
}

} // namespace layer
