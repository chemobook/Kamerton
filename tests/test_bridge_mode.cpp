// The Bridge mode of the stick: only the browser switches it on; no standby, no switching off; the screen dims after 5 minutes;
// a short press keeps it, a long press of the big button leaves it.
#include "test.h"
#include "bridge_mode.h"
using namespace bridge;

TEST("Bridge mode: off at the start; set and cleared") {
    set_mode(false);
    CHECK(!mode());
    set_mode(true);
    CHECK(mode());
    set_mode(false);
    CHECK(!mode());
}
TEST("Bridge mode: no standby and no switching off while it is on, as before when it is off") {
    CHECK(standby_allowed(false, false));
    CHECK(!standby_allowed(false, true));     // a measurement in work
    CHECK(!standby_allowed(true, false));     // the Bridge mode
    CHECK(!standby_allowed(true, true));
}
TEST("Bridge mode: the screen dims after 5 minutes without a press, the measurement goes on") {
    CHECK(!dim_now(true, 4LL * 60 * 1000000));
    CHECK(dim_now(true, 5LL * 60 * 1000000 + 1));
    CHECK(!dim_now(false, 60LL * 60 * 1000000));   // outside the mode the normal standby rules apply
}
TEST("Bridge mode: buttons: a short press does not leave, a long press of the big button does, the side button does nothing") {
    CHECK(key_in_mode(true, false) == Key::NEXT_PAGE);
    CHECK(key_in_mode(true, true) == Key::EXIT);
    CHECK(key_in_mode(false, false) == Key::NONE);
    CHECK(key_in_mode(false, true) == Key::NONE);
}
