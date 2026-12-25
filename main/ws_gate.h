#pragma once
// Whether to wait for a WebSocket client's socket before a send (main/web.cpp send_job). The server task is single, so a client
// that does not read must not hold it; but a healthy client's TCP buffer is often full for a few ms (lwip reports a socket writable
// only when about half the buffer is free), and skipping every such moment loses most of a fast stream (Cardputer, 0.5.3-c1: 12 frames in 30 s).
// So: a client that was ready last time is waited for up to WAIT_US; one that was not ready is checked without waiting for LAG_US.
#include <cstdint>

namespace wsgate {
constexpr int WAIT_US = 40000;
constexpr int64_t LAG_US = 2000000;   // the 40 ms wait costs the server task at most 20 ms a second per lagging client

struct Gate {
    int64_t lag_until = 0;
    int wait_us(int64_t now) const { return now < lag_until ? 0 : WAIT_US; }
    void result(bool ready, int64_t now) { lag_until = ready ? 0 : now + LAG_US; }
};
}  // namespace wsgate
