// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/DataSource.h"
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace deck {

static int OpenUdp(int port) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(fd, (sockaddr*)&a, sizeof a) != 0) {
        close(fd);
        return -1;
    }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    return fd;
}

DataSource::~DataSource() {
    if (fd_ >= 0)
        close(fd_);
}

bool DataSource::Open(int listen_port, int worker_port) {
    worker_port_ = worker_port;
    fd_ = OpenUdp(listen_port);
    return fd_ >= 0;
}

bool DataSource::Drain(deck_frame& latest) {
    bool got = false;
    for (;;) {
        deck_frame f;
        const ssize_t n = read(fd_, &f, sizeof f);
        if (n < 0)
            break;
        if (n == (ssize_t)sizeof f && f.magic == DECK_FRAME_MAGIC) {
            latest = f;
            got = true;
        }
    }
    return got;
}

void DataSource::SendWant(uint32_t signals, uint32_t codes_serial) {
    if (fd_ < 0 || pipe_)
        return;
    deck_want w;
    w.magic = DECK_WANT_MAGIC;
    w.signals = signals;
    w.codes_serial = codes_serial;
    sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)worker_port_);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sendto(fd_, &w, sizeof w, 0, (sockaddr*)&a, sizeof a);
}

ControlPort::~ControlPort() {
    if (fd_ >= 0)
        close(fd_);
}

bool ControlPort::Open(int port) {
    fd_ = OpenUdp(port);
    return fd_ >= 0;
}

Cmd ParseCommand(const std::string& line0, std::string& arg) {
    std::string line = line0;
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' '))
        line.pop_back();
    const size_t sp = line.find(' ');
    const std::string verb = line.substr(0, sp);
    arg = sp == std::string::npos ? std::string() : line.substr(sp + 1);
    if (verb == "left" || verb == "ccw")
        return Cmd::RotateLeft;
    if (verb == "right" || verb == "cw")
        return Cmd::RotateRight;
    if (verb == "press")
        return Cmd::Press;
    if (verb == "back")
        return Cmd::Back;
    if (verb == "option")
        return Cmd::Option;
    if (verb == "settings")
        return Cmd::Settings;
    if (verb == "show")
        return Cmd::Show;
    if (verb == "hide")
        return Cmd::Hide;
    if (verb == "snap")
        return Cmd::Snapshot;
    if (verb == "stats")
        return Cmd::Stats;
    if (verb == "quit")
        return Cmd::Quit;
    return Cmd::None;
}

Cmd ControlPort::Next(std::string& arg) {
    char buf[512];
    for (;;) {
        sockaddr_in from;
        socklen_t len = sizeof from;
        memset(&from, 0, sizeof from);
        const ssize_t n = recvfrom(fd_, buf, sizeof buf - 1, 0, (sockaddr*)&from, &len);
        if (n < 0)
            return Cmd::None;
        buf[n] = 0;
        from_addr_ = from.sin_addr.s_addr;
        from_port_ = from.sin_port;
        const Cmd c = ParseCommand(buf, arg);
        if (c != Cmd::None)
            return c;
    }
}

void ControlPort::Reply(const char* text) {
    if (fd_ < 0 || !from_port_)
        return;
    sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = from_port_;
    a.sin_addr.s_addr = from_addr_;
    sendto(fd_, text, strlen(text), 0, (sockaddr*)&a, sizeof a);
}

} // namespace deck
