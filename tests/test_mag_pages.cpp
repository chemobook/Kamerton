// The Magnetometer pages of the stick: one plug screen with no sensor, the four pages with one.
#include "test.h"
#include "mag_pages.h"
using namespace magpages;

TEST("Magnetometer pages: no sensor is one plug screen, no pages to turn") {
    CHECK(stub(false));
    CHECK(count(false, 4) == 1);
    for (int i = 0; i < 4; ++i) { CHECK(next(false, i, 1, 4) == 0); CHECK(next(false, i, -1, 4) == 0); }
}
TEST("Magnetometer pages: with the sensor all four pages come, the button turns them round") {
    CHECK(!stub(true));
    CHECK(count(true, 4) == 4);
    CHECK(next(true, 0, 1, 4) == 1);
    CHECK(next(true, 3, 1, 4) == 0);
    CHECK(next(true, 0, -1, 4) == 3);
}
TEST("Magnetometer pages: the sensor is plugged in and then pulled out: the plug is back, from any page") {
    bool found = false;
    int page = 21;   // the first page (the plug when nothing is on the wires)
    CHECK(show(found, page, 21) == 21);
    found = true;                       // plugged in: the pages appear, the stick goes on
    page = 22;
    CHECK(show(found, page, 21) == 22);
    CHECK(count(found, 4) == 4);
    found = false;                      // pulled out while the stick stands on the third page
    CHECK(show(found, page, 21) == 21);
    CHECK(count(found, 4) == 1);
}
