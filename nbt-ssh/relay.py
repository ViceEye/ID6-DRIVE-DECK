#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""TCP relay: 127.0.0.1:<listen_port>  ->  <target_host>:<target_port>.

The SSH client runs in Docker, but only the Mac has the ENET link (169.254.x.x) to the car: the container
connects to host.docker.internal:<listen_port> and this relay forwards the bytes to the head unit.

Usage: relay.py <listen_port> <target_host> <target_port>
Binds to loopback only, so nothing on your network can reach the car through it.
"""
import socket
import sys
import threading


def pump(src, dst):
    try:
        while True:
            data = src.recv(65536)
            if not data:
                break
            dst.sendall(data)
    except OSError:
        pass
    finally:
        for s in (src, dst):
            try:
                s.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass


def handle(client, target):
    try:
        upstream = socket.create_connection(target, timeout=10)
        upstream.settimeout(None)
    except OSError as e:
        print(f"relay: cannot reach {target[0]}:{target[1]} ({e})", file=sys.stderr, flush=True)
        client.close()
        return
    threading.Thread(target=pump, args=(client, upstream), daemon=True).start()
    pump(upstream, client)
    client.close()
    upstream.close()


def main():
    if len(sys.argv) != 4:
        print(__doc__, file=sys.stderr)
        sys.exit(2)
    listen_port, host, port = int(sys.argv[1]), sys.argv[2], int(sys.argv[3])
    server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(("127.0.0.1", listen_port))
    server.listen(4)
    print(f"relay: 127.0.0.1:{listen_port} -> {host}:{port}", file=sys.stderr, flush=True)
    while True:
        client, _ = server.accept()
        threading.Thread(target=handle, args=(client, (host, port)), daemon=True).start()


if __name__ == "__main__":
    main()
