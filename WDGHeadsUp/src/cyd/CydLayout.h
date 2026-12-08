#pragma once
// Shared CYD geometry: CydDisplay.cpp draws with it and CydTouch.cpp hit-tests
// with it, so a button is always tapped where it is drawn.
//
// ESP32-2432S028R, 2-USB revision, landscape 320x240:
//   left 240x240  : the 3x3 or 5x5 sector grid
//   right 80x240  : title, GPS/BLE state, status, clock, heading, buttons
#include <stdint.h>

namespace cyd {

// Panel and touch wiring on the 2-USB CYD.
constexpr int8_t kLcdDc = 2, kLcdCs = 15, kLcdSck = 14, kLcdMosi = 13, kLcdMiso = 12;
constexpr int8_t kBacklight = 21;
constexpr int8_t kTouchCs = 33, kTouchIrq = 36, kTouchSck = 25, kTouchMosi = 32,
                 kTouchMiso = 39;

constexpr int kWidth = 320, kHeight = 240;

// 3x3: 76 px tiles on an 80 px pitch.
constexpr int kGrid3Origin = 2, kGrid3Pitch = 80, kGrid3Tile = 76;
// 5x5: 44 px tiles on a 48 px pitch.
constexpr int kGrid5Origin = 2, kGrid5Pitch = 48, kGrid5Tile = 44;

// Right-hand side panel.
constexpr int kSideX = 242, kSideW = 76;
constexpr int kSideButtonH = 36;
constexpr int kSideButtonY[3] = {120, 160, 200};  // GRID toggle, OPER, SET

// Full-screen pages (Sector Intel, Operator, Gang, Settings): BACK in the
// top-right corner.
constexpr int kBackX = 250, kBackY = 2, kBackW = 68, kBackH = 28;
// Sector Intel: LOSS / TIERS toggle left of BACK, when the sector has losses.
constexpr int kLossButtonX = 166, kLossButtonW = 76;

// Operator page bottom row: GANG and SETTINGS.
constexpr int kCardButtonY = 204, kCardButtonH = 34;
constexpr int kCardButtonX[2] = {8, 164};
constexpr int kCardButtonW = 148;

// Settings page: three choice buttons per row.
constexpr int kChoiceX[3] = {10, 113, 216};
constexpr int kChoiceW = 94, kChoiceH = 40;
constexpr int kBrightnessRowY = 66, kStaleRowY = 140;
// Settings page: full-width CALIBRATE TOUCH button along the bottom.
constexpr int kCalibrateY = 196, kCalibrateH = 38;

// Drawn by CydDisplay.cpp for CydTouch.cpp's calibration: one crosshair at
// (x, y), step of total.
void drawTouchCalibrationTarget(int x, int y, int step, int total);
// True when the sector on Sector Intel has a loss detail from the phone.
bool detailHasLoss();

inline bool inside(int x, int y, int left, int top, int w, int h) {
  return x >= left && x < left + w && y >= top && y < top + h;
}

}  // namespace cyd
