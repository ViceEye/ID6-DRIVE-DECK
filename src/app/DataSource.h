// SPDX-License-Identifier: GPL-3.0-or-later
// UDP endpoints on 127.0.0.1: data frames from the reader (deck_frame), signal requests back to it (deck_want),
// and a text control port (knob/visibility commands from the entry plugin).
#pragma once
#include "app/wire/deck_frame.h"
#include <string>

namespace deck {

class DataSource {
public:
    ~DataSource();
    bool Open(int listen_port = DECK_PLUGIN_PORT, int worker_port = DECK_WORKER_PORT);
    // Frames from a pipe instead of UDP; takes ownership of the read end.
    void AttachFd(int fd) {
        fd_ = fd;
        pipe_ = true;
    }
    int Fd() const { return fd_; }
    // Reads every queued datagram; keeps the newest valid frame. True if one arrived.
    bool Drain(deck_frame& latest);
    void SendWant(uint32_t signals, uint32_t codes_serial);

private:
    int fd_ = -1;
    int worker_port_ = 0;
    bool pipe_ = false;
};

enum class Cmd { None, RotateLeft, RotateRight, Press, Back, Option, Settings, Show, Hide, Snapshot, Quit, Stats };

class ControlPort {
public:
    ~ControlPort();
    bool Open(int port);
    int Fd() const { return fd_; }
    // Next queued command (non-blocking); arg receives its optional argument (snapshot path).
    Cmd Next(std::string& arg);
    // Answers whoever sent the last command.
    void Reply(const char* text);

private:
    int fd_ = -1;
    uint32_t from_addr_ = 0; // network order
    uint16_t from_port_ = 0;
};

Cmd ParseCommand(const std::string& line, std::string& arg);

} // namespace deck
