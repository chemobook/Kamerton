// The fine sound spectrum ring (main/fine_ring.h): the copy must never go past the buffer the caller sized beforehand.
// Under AddressSanitizer a copy of more frames than the vector holds stops the test run.
#include "fine_ring.h"
#include "test.h"

namespace {
constexpr int RING = 16, LINES = 511;
struct Ring {
    std::vector<uint8_t> frames = std::vector<uint8_t>(size_t(RING) * LINES);
    int64_t times[RING] = {};
    uint32_t head = 0;
    void push(uint8_t v) {
        std::fill_n(frames.begin() + size_t(head % RING) * LINES, LINES, v);
        times[head % RING] = int64_t(head) * 33000;
        ++head;
    }
    int pending(uint32_t seq) const { return int(std::min<uint32_t>(head - seq, RING)); }
};
}  // namespace

TEST("Fine spectrum: a frame that arrives between the size and the copy does not overflow the buffer") {
    Ring r;
    uint32_t seq = 0;
    for (int i = 0; i < 5; ++i) r.push(uint8_t(i + 1));
    int nf = r.pending(seq);                                   // the caller sizes its buffer for these
    std::vector<uint8_t> buf(size_t(nf) * (2 + LINES));        // exactly that, as web.cpp does
    r.push(6); r.push(7);                                      // two more frames come before the copy
    int n = soundmeter::fine_copy(buf.data(), r.frames.data(), r.times, RING, LINES, r.head, seq, nf, 1000000);
    CHECK(n == nf && n == 5);
    CHECK(seq == 5);                                           // the two new ones wait
    CHECK(buf[2] == 1 && buf[size_t(4) * (2 + LINES) + 2] == 5);   // oldest first
    std::vector<uint8_t> b2(size_t(2) * (2 + LINES));
    CHECK(soundmeter::fine_copy(b2.data(), r.frames.data(), r.times, RING, LINES, r.head, seq, 2, 1000000) == 2);
    CHECK(seq == 7 && b2[2] == 6 && b2[size_t(1) * (2 + LINES) + 2] == 7);
}
TEST("Fine spectrum: a reader that fell behind gets only the frames still kept, oldest first") {
    Ring r;
    uint32_t seq = 0;
    for (int i = 0; i < 40; ++i) r.push(uint8_t(i));
    std::vector<uint8_t> buf(size_t(RING) * (2 + LINES));
    CHECK(soundmeter::fine_copy(buf.data(), r.frames.data(), r.times, RING, LINES, r.head, seq, RING, 2000000) == RING);
    CHECK(buf[2] == 24 && seq == 40);                          // frames 24..39
    CHECK(soundmeter::fine_copy(buf.data(), r.frames.data(), r.times, RING, LINES, r.head, seq, RING, 2000000) == 0);
    CHECK(soundmeter::fine_copy(buf.data(), r.frames.data(), r.times, RING, LINES, r.head, seq, 0, 2000000) == 0);
    uint16_t age; memcpy(&age, buf.data(), 2);
    CHECK(age == (2000000 - int64_t(24) * 33000) / 1000);
}

// The real ring (the one soundmeter.cpp uses): every line of every frame comes back where it was put.
TEST("Fine spectrum: each frame comes back with its own lines, not shifted by its index") {
    constexpr int LN = 255;
    soundmeter::FineRing<16, LN> r;
    uint8_t line[LN];
    for (int f = 0; f < 20; ++f) {
        for (int k = 0; k < LN; ++k) line[k] = uint8_t(f * 7 + k * 3);   // a pattern that differs per frame and per line
        r.push(line, int64_t(f) * 33000);
    }
    uint32_t seq = 4;                                          // frames 4..19
    std::vector<uint8_t> buf(size_t(16) * (2 + LN));
    CHECK(r.copy(buf.data(), seq, 16, 1000000) == 16);
    bool ok = true;
    for (int i = 0; i < 16; ++i)
        for (int k = 0; k < LN; ++k)
            if (buf[size_t(i) * (2 + LN) + 2 + k] != uint8_t((4 + i) * 7 + k * 3)) ok = false;
    CHECK(ok);
}

#include "ws_gate.h"
TEST("WebSocket send gate: a ready client is waited for, a lagging one is only looked at, and it is looked at again after a second") {
    wsgate::Gate g;
    CHECK(g.wait_us(0) == wsgate::WAIT_US);                    // new client: waits a little for a full buffer
    g.result(true, 1000);
    CHECK(g.wait_us(2000) == wsgate::WAIT_US);
    g.result(false, 5000000);                                  // the buffer stayed full
    CHECK(g.wait_us(5000100) == 0);                            // no more waiting: nobody holds the server task
    CHECK(g.wait_us(5000000 + wsgate::LAG_US - 1) == 0);
    CHECK(g.wait_us(5000000 + wsgate::LAG_US) == wsgate::WAIT_US);   // a second later it may be waited for again
    g.result(false, 6000000);
    g.result(true, 6000200);                                   // it caught up
    CHECK(g.wait_us(6000300) == wsgate::WAIT_US);
}
