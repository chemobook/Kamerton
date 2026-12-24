#pragma once
// The fine sound spectrum for the page: frames kept in a small ring, handed out oldest first into a buffer the caller sized
// beforehand from fine_pending(). A frame can arrive between that call and the copy, so the copy must be limited to what the
// caller made room for (max_frames); the rest waits for the next call.
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace soundmeter {

// frames: ring x lines bytes; times: when each frame is centred (us). head = frames written so far, seq = the reader's count
// (advanced past what was taken). Each frame goes out as [u16 age in ms][lines bytes]. Returns the frames written.
inline int fine_copy(uint8_t *out, const uint8_t *frames, const int64_t *times, int ring, int lines, uint32_t head,
                     uint32_t &seq, int max_frames, int64_t now_us) {
    uint32_t start = head - seq > uint32_t(ring) ? head - uint32_t(ring) : seq;   // at most the frames still kept
    int n = int(std::min<uint32_t>(head - start, uint32_t(std::max(0, max_frames))));
    for (int i = 0; i < n; ++i) {
        uint32_t idx = (start + uint32_t(i)) % uint32_t(ring);
        int64_t age = (now_us - times[idx]) / 1000;
        uint16_t a = uint16_t(std::min<int64_t>(std::max<int64_t>(age, 0), 65535));
        memcpy(out, &a, 2);
        memcpy(out + 2, frames + size_t(idx) * size_t(lines), size_t(lines));
        out += 2 + lines;
    }
    seq = start + uint32_t(n);
    return n;
}

}  // namespace soundmeter
