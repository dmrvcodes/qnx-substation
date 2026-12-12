#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""A UDP forwarder on loopback that drops packets, to test protd with sampled values lost on the wire.

    udp_loss.py LISTEN_PORT DEST_PORT PERIOD BURST

Forwards everything that arrives on 127.0.0.1:LISTEN_PORT to 127.0.0.1:DEST_PORT, except BURST packets in
a row out of every PERIOD (PERIOD 0: drop nothing). Stops after 5 s without traffic and prints the counts.
"""
import socket
import sys


def main():
    listen_port, dest_port, period, burst = map(int, sys.argv[1:5])
    rx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    rx.bind(("127.0.0.1", listen_port))
    rx.settimeout(5)
    tx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    seen = dropped = 0
    try:
        while True:
            data = rx.recv(2048)
            seen += 1
            if period and seen % period < burst:
                dropped += 1
                continue
            tx.sendto(data, ("127.0.0.1", dest_port))
    except socket.timeout:
        pass
    print(f"udp_loss: {seen} packets, {dropped} dropped", file=sys.stderr)


if __name__ == "__main__":
    main()
