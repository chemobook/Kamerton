#pragma once
// The grid of the measurement screens («Замер вибрации», the tachometer plug) and the pictures of the machines.
// ONE grid on every screen (240x135): a text column on the left (x 4..154: the heading in 18 px at y 3, the choices
// in 18 px from y 30 every 26 px, the lit one in a bar x 2..156, 24 px high), a plate with the picture on the right
// (x 158..236, y 12..74; y 12..106 where there is no caption), under the plate two lines of the caption in 14 px grey
// (y 78 and 94), and at the bottom ONE line of the buttons in 14 px grey (y 116, centred).
// Pictures are drawn from these tables by ui.cpp, and read from here by tools/render_guide_screens.py (that is how the
// pictures of the screens are the firmware's own): 'C' a ring (cx, cy, r), 'R' a rectangle outline (x0, y0, x1, y1),
// 'L' a straight line (x0, y0, x1, y1); 2 px thick, from the middle of the plate, in screen pixels (x scale k below).
#include <cstdint>

namespace gart {
constexpr int RX = 4, RW = 150;                 // the text column (to x 154: the lit bar ends at 156, the plate starts at 158)
constexpr int BAR_X0 = 2, BAR_X1 = 156, BAR_H = 24;
constexpr int TITLE_Y = 3, ITEM_Y = 30, ITEM_STEP = 26;
constexpr int PX0 = 158, PY0 = 12, PX1 = 236, PY1_CAP = 74, PY1_TALL = 106;   // the plate
constexpr int CAP_Y0 = 78, CAP_Y1 = 94;         // the caption lines (centred under the plate)
constexpr int FOOT_Y = 116;
// The phone screen (the QR of the network): the white plate, the code in it (modules 4 px: 121 / 29), the text column to the right.
constexpr int QR_PX = 1, QR_PY = 4, QR_PS = 127, QR_X = 4, QR_Y = 7, QR_W = 121, QR_TX = 130;

struct Prim { char op; int8_t a, b, c, d; };

enum Art : uint8_t { ART_H, ART_V, ART_U };

// Horizontal: motor with fins, the shaft with the coupling, the pump on the same shaft, a base line. u across (to the right), v down.
constexpr Prim H[] = {
    {'C', 17, 0, 14, 0}, {'C', 17, 0, 4, 0},
    {'R', -36, -12, -6, 12},
    {'L', -31, -9, -31, 9}, {'L', -25, -9, -25, 9}, {'L', -19, -9, -19, 9}, {'L', -13, -9, -13, 9}, {'L', -7, -9, -7, 9},
    {'R', -6, -3, 4, 3}, {'L', -1, -6, -1, 6},
    {'R', 14, -22, 20, -14},
    {'L', -36, 24, 33, 24},
};
// Vertical: the motor on top, the pump under it (drawn at 0.8 where there is a caption under the plate).
constexpr Prim V[] = {
    {'C', 0, 18, 12, 0}, {'C', 0, 18, 4, 0},
    {'R', -12, -26, 12, -4},
    {'L', -8, -23, -8, -7}, {'L', -4, -23, -4, -7}, {'L', 0, -23, 0, -7}, {'L', 4, -23, 4, -7}, {'L', 8, -23, 8, -7},
    {'R', -3, -4, 3, 4},
    {'L', -26, 32, 26, 32},
};
// A unit: a casing with the grille on the left and the fan on the right.
constexpr Prim U[] = {
    {'C', 16, 0, 10, 0},
    {'R', -32, -22, 32, 22},
    {'R', -24, -14, -2, 14},
    {'L', -36, 28, 36, 28},
};
struct ArtDef { const Prim *p; int n; float k_cap, k_tall; };
constexpr ArtDef ARTS[3] = {{H, int(sizeof(H) / sizeof(H[0])), 1.0f, 1.0f},
                            {V, int(sizeof(V) / sizeof(V[0])), 0.8f, 1.0f},
                            {U, int(sizeof(U) / sizeof(U[0])), 1.0f, 1.0f}};

// The red dot: where the stick stands, by the point (0 motor at the coupling, 1 motor far end, 2 pump at the coupling, 3 pump far end).
constexpr int8_t DOT_H[4][2] = {{-10, -12}, {-33, -12}, {9, -11}, {31, 0}};
constexpr int8_t DOT_V[4][2] = {{0, -4}, {0, -26}, {0, 7}, {0, 31}};
constexpr int DOT_R = 5;
// The stick on a unit (green): upright with the USB port down, or on its side with the USB to the motor; the middle of the grille.
constexpr int STICK_X = -13, STICK_Y = 0;
}  // namespace gart
