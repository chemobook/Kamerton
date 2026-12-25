#!/usr/bin/env python3
"""Hardware check of the live stream (the 'W' waveform packets on /ws, no login needed).

  python3 tools/ws_gap_test.py <stick-ip> <seconds> [--slow-after S --slow-hold H]

One fast client reads the stream and reports the intervals between W packets. With --slow-after the script
also connects a client that does not read for H seconds (a stalled browser tab); the fast client must not
freeze (every interval below ~0.6 s) and the stalled client is dropped by the stick.
"""
import argparse, base64, os, socket, struct, subprocess, sys, threading, time


def connect(host, rcvbuf=None):
    s = socket.socket()
    if rcvbuf:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, rcvbuf)
    s.connect((host, 80))
    key = base64.b64encode(os.urandom(16)).decode()
    s.send(f"GET /ws HTTP/1.1\r\nHost: {host}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
           f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
    buf = b""
    while b"\r\n\r\n" not in buf:
        buf += s.recv(4096)
    head, buf = buf.split(b"\r\n\r\n", 1)
    assert b" 101 " in head.split(b"\r\n")[0], head
    m = os.urandom(4)
    s.send(bytes([0x81, 0x82]) + m + bytes(b ^ m[i % 4] for i, b in enumerate(b"hi")))
    return s, buf


def slow(host, after, hold):
    time.sleep(after)
    s, _ = connect(host, 2048)
    print(f"slow client connected at +{after:.0f} s, not reading for {hold:.0f} s", flush=True)
    time.sleep(hold)
    s.settimeout(3)
    try:
        n = 0
        while s.recv(65536):
            n += 1
        print("slow client: the stick closed the socket", flush=True)
    except Exception as e:
        print("slow client: still open after the hold" if isinstance(e, socket.timeout) else f"slow client: {e!r}", flush=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("host"); ap.add_argument("seconds", type=float)
    ap.add_argument("--slow-after", type=float); ap.add_argument("--slow-hold", type=float, default=60)
    a = ap.parse_args()
    if a.slow_after is not None:
        threading.Thread(target=slow, args=(a.host, a.slow_after, a.slow_hold), daemon=True).start()
    s, buf = connect(a.host)
    s.settimeout(15)

    def rd(n):
        nonlocal buf
        while len(buf) < n:
            c = s.recv(65536)
            if not c:
                raise EOFError
            buf += c
        r, buf = buf[:n], buf[n:]
        return r
    W, t0 = [], time.time()
    try:
        while time.time() - t0 < a.seconds:
            b0, b1 = rd(2); ln = b1 & 0x7F
            if ln == 126: ln = struct.unpack(">H", rd(2))[0]
            elif ln == 127: ln = struct.unpack(">Q", rd(8))[0]
            d = rd(ln)
            if (b0 & 15) == 2 and d[:1] == b"W":
                W.append(time.time())
    except Exception as e:
        print("fast client stopped:", repr(e))
    iv = sorted((b - a_) * 1000 for a_, b in zip(W, W[1:]))
    if not iv:
        print("no W packets (is the stick on the vibration screen?)"); return 1
    p = lambda q: round(iv[min(len(iv) - 1, int(len(iv) * q))])
    print(f"W {len(W)} packets, p50 {p(.5)} p95 {p(.95)} p99 {p(.99)} max {round(iv[-1])} ms, over 600 ms: {sum(x > 600 for x in iv)}")
    return 0 if iv[-1] < 600 else 2


if __name__ == "__main__":
    sys.exit(main())
