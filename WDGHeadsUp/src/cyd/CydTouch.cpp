// CYD implementation of Touch.h: XPT2046 resistive touch on its own SPI bus.
//
// Taps only, acted on at release. Resistive panels make swipes unreliable, so
// every screen change on the CYD is a visible button or a tile tap
// (see CydLayout.h for where each one is).
#include <Arduino.h>
#include <SPI.h>
#include "Touch.h"
#include "Display.h"
#include "CydLayout.h"

using namespace cyd;

namespace {
SPIClass touchSpi(VSPI);
const SPISettings kTouchSpi(2000000, MSBFIRST, SPI_MODE0);

// One 12-bit XPT2046 conversion. 0xB1/0xC1 measure pressure (Z1/Z2),
// 0xD1 is X, 0x91 is Y; the final 0xD0 powers the ADC down between reads.
uint16_t xptRead(uint8_t command) {
  touchSpi.transfer(command);
  const uint16_t hi = touchSpi.transfer(0);
  const uint16_t lo = touchSpi.transfer(0);
  return static_cast<uint16_t>(((hi << 8) | lo) >> 3) & 0x0FFF;
}

// Raw XPT2046 range on the 2-USB CYD in landscape (rotation 1). If taps land
// off target, the serial log's "TOUCH raw=" lines give the values to adjust.
constexpr int kRawXMin = 200, kRawXMax = 3700;
constexpr int kRawYMin = 240, kRawYMax = 3800;

uint32_t lastTouchActivityMs = 0;

bool readPoint(int& x, int& y, int& rawX, int& rawY) {
  // The IRQ line goes low while the panel is pressed; skip SPI otherwise.
  if (digitalRead(kTouchIrq) == HIGH) return false;
  touchSpi.beginTransaction(kTouchSpi);
  digitalWrite(kTouchCs, LOW);
  const int z = 4095 + xptRead(0xB1) - xptRead(0xC1);
  xptRead(0xD1);  // first X sample after a mux change is noisy; discard
  int sumX = 0, sumY = 0;
  for (int i = 0; i < 3; ++i) { sumX += xptRead(0xD1); sumY += xptRead(0x91); }
  xptRead(0xD0);
  digitalWrite(kTouchCs, HIGH);
  touchSpi.endTransaction();
  if (z < 200) return false;  // too light: noise, not a finger
  rawX = sumX / 3; rawY = sumY / 3;
  x = constrain(map(rawX, kRawXMin, kRawXMax, 0, kWidth - 1), 0, kWidth - 1);
  y = constrain(map(rawY, kRawYMin, kRawYMax, 0, kHeight - 1), 0, kHeight - 1);
  return true;
}

void backToGrid(Navigation& nav) {
  nav.screen = nav.screen == SCREEN_DETAIL && nav.detailFrom5x5 ? SCREEN_5X5 : SCREEN_3X3;
  nav.detailFrom5x5 = false;
  nav.detailPage = 0;
}

bool backTapped(int x, int y) { return inside(x, y, kBackX - 6, 0, kWidth - kBackX + 6, kBackH + 8); }

// Returns true when the screen should be redrawn.
bool handleTap(Navigation& nav, int x, int y) {
  switch (nav.screen) {
    case SCREEN_3X3:
    case SCREEN_5X5: {
      if (x >= kSideX - 2) {
        for (int i = 0; i < 3; ++i) {
          if (!inside(x, y, kSideX, kSideButtonY[i] - 2, kSideW, kSideButtonH + 4)) continue;
          if (i == 0) nav.screen = nav.screen == SCREEN_3X3 ? SCREEN_5X5 : SCREEN_3X3;
          else if (i == 1) nav.screen = SCREEN_CARD;
          else nav.screen = SCREEN_SETTINGS;
          return true;
        }
        return false;
      }
      if (nav.screen == SCREEN_3X3) {
        const int col = (x - kGrid3Origin) / kGrid3Pitch, row = (y - kGrid3Origin) / kGrid3Pitch;
        if (col < 0 || col > 2 || row < 0 || row > 2) return false;
        nav.selectedSector = sectorIndexForGridPosition(row * 3 + col);
        nav.detailFrom5x5 = false;
      } else {
        const int col = (x - kGrid5Origin) / kGrid5Pitch, row = (y - kGrid5Origin) / kGrid5Pitch;
        if (col < 0 || col > 4 || row < 0 || row > 4) return false;
        nav.selectedSector5x5 = row * 5 + col;
        nav.detailFrom5x5 = true;
      }
      nav.detailPage = 0;
      nav.screen = SCREEN_DETAIL;
      return true;
    }
    case SCREEN_DETAIL:
      backToGrid(nav);  // any tap returns to the grid it came from
      return true;
    case SCREEN_CARD:
      if (backTapped(x, y)) { backToGrid(nav); return true; }
      if (inside(x, y, kCardButtonX[0], kCardButtonY - 4, kCardButtonW, kCardButtonH + 8)) {
        nav.screen = SCREEN_TEAM; return true;
      }
      if (inside(x, y, kCardButtonX[1], kCardButtonY - 4, kCardButtonW, kCardButtonH + 8)) {
        nav.screen = SCREEN_SETTINGS; return true;
      }
      return false;
    case SCREEN_TEAM:
      if (backTapped(x, y)) { nav.screen = SCREEN_CARD; return true; }
      return false;
    case SCREEN_SETTINGS:
    case SCREEN_VISUALIZER_SETTINGS:
      if (backTapped(x, y)) { backToGrid(nav); return true; }
      for (int i = 0; i < 3; ++i) {
        if (inside(x, y, kChoiceX[i], kBrightnessRowY - 4, kChoiceW, kChoiceH + 8)) {
          setSettingsBrightnessLevel(static_cast<uint8_t>(i));
          return false;  // only the buttons repaint
        }
        if (inside(x, y, kChoiceX[i], kStaleRowY - 4, kChoiceW, kChoiceH + 8)) {
          static const uint16_t minutes[3] = {30, 60, 240};
          selectStaleIntervalMinutes(minutes[i]);
          return false;
        }
      }
      return false;
  }
  return false;
}
}  // namespace

void initializeTouch() {
  pinMode(kTouchCs, OUTPUT);
  digitalWrite(kTouchCs, HIGH);
  pinMode(kTouchIrq, INPUT);
  touchSpi.begin(kTouchSck, kTouchMiso, kTouchMosi, kTouchCs);
  Serial.println("CYD XPT2046 touch ready");
}

uint32_t touchLastActivityMs() { return lastTouchActivityMs; }

bool touchFingerDown() {
  static uint32_t lastReadAt = 0;
  static bool lastDown = false;
  const uint32_t now = millis();
  if (now - lastReadAt < 50) return lastDown;
  lastReadAt = now;
  int x, y, rx, ry;
  lastDown = readPoint(x, y, rx, ry);
  return lastDown;
}

void pollTouch(Navigation& navigation) {
  static bool down = false;
  static int startX = 0, startY = 0, startRawX = 0, startRawY = 0;
  static uint32_t downAt = 0, lastActionAt = 0, lastPollAt = 0;
  const uint32_t now = millis();
  if (now - lastPollAt < 30) return;
  lastPollAt = now;
  int x, y, rawX, rawY;
  if (readPoint(x, y, rawX, rawY)) {
    lastTouchActivityMs = now;
    if (!down) {
      down = true; startX = x; startY = y; startRawX = rawX; startRawY = rawY; downAt = now;
    }
    return;
  }
  if (!down) return;
  down = false;
  if (now - lastActionAt < 300 || now - downAt > 1500) return;
  Serial.printf("TOUCH raw=%d,%d -> %d,%d screen=%d\n", startRawX, startRawY, startX, startY,
                static_cast<int>(navigation.screen));
  if (handleTap(navigation, startX, startY)) {
    lastActionAt = now;
    showScreen(navigation);
  } else {
    lastActionAt = now;
  }
}
