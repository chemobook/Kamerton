#pragma once
// The pages of the Magnetometer function on the stick. With no sensor on the wires every page would say the same, so there is
// one plug screen and no pages to turn; when the sensor answers the pages appear, when it goes the plug is back. Plain C++, tested.
namespace magpages {
constexpr bool stub(bool found) { return !found; }
// How many pages the function has right now (the page dots follow this).
constexpr int count(bool found, int all) { return found ? all : 1; }
// The page to show: with no sensor always the first one (the plug), even if the stick stood on another page when it went.
constexpr int show(bool found, int page, int first) { return found ? page : first; }
// The index after a step of the blue button: with no sensor there is nowhere to go.
constexpr int next(bool found, int idx, int dir, int n) { return found ? (idx + dir + n) % n : 0; }
}  // namespace magpages
