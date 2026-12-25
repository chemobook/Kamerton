// An open phone page and standby: on the battery 15 minutes after the last real use at most; on USB no limit unless the chip is hot.
#include "test.h"
#include "idle_policy.h"
using namespace idle;
constexpr int64_t MIN = 60LL * 1000000;

TEST("Keepalive: nothing before the first real use") {
    CHECK(!keepalive_ok(0, 100 * MIN, true, 40.f));
}
TEST("Keepalive: on the battery the page holds for 15 minutes, then no more") {
    CHECK(keepalive_ok(MIN, 10 * MIN, false, 40.f));
    CHECK(keepalive_ok(MIN, 16 * MIN, false, 40.f));
    CHECK(!keepalive_ok(MIN, 16 * MIN + 1, false, 40.f));
    CHECK(!keepalive_ok(MIN, 600 * MIN, false, 30.f));
}
TEST("Keepalive: on USB the page holds without a limit while the chip is cool") {
    CHECK(keepalive_ok(MIN, 600 * MIN, true, 58.f));
    CHECK(keepalive_ok(MIN, 600 * MIN, true, 64.9f));
}
TEST("Keepalive: on USB a hot or unknown chip brings the 15-minute limit back") {
    CHECK(!keepalive_ok(MIN, 600 * MIN, true, 65.f));
    CHECK(!keepalive_ok(MIN, 600 * MIN, true, -1000.f));
    CHECK(keepalive_ok(MIN, 10 * MIN, true, 70.f));   // inside the 15 minutes the page holds as before
}
