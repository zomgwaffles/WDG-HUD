// CYD implementation of Touch.h: XPT2046 resistive touch, bit-banged SPI.
//
// H8.55: the touch chip is driven in software on its own pins (25/32/39/33)
// so the ESP32's VSPI bus is free for the microSD card. The XPT2046 reads a
// few bytes per sample, so software SPI costs well under a millisecond.
//
// Taps only. Resistive panels make swipes unreliable, so every screen change
// on the CYD is a visible button or a tile tap (see CydLayout.h).
//
// A tap acts as soon as the press is steady (three agreeing samples, ~60 ms),
// not on release: lifting a finger off a resistive panel is slow and noisy.
// The next tap needs a clean release first, so one press is one action.
//
// Touch is calibrated per board: four crosshair taps, saved in NVS. It runs
// on the first boot without a saved calibration, and from Settings.
#include <Arduino.h>
#include <Preferences.h>
#include "Touch.h"
#include "Display.h"
#include "CydLayout.h"

using namespace cyd;

namespace {
// SPI mode 0, MSB first: the chip shifts out on the falling edge, we sample
// after the rising edge. Each half-clock is >= 1 us (the XPT2046 needs 200 ns).
uint8_t xptTransfer(uint8_t out) {
  uint8_t in = 0;
  for (int bit = 7; bit >= 0; --bit) {
    digitalWrite(kTouchMosi, (out >> bit) & 1 ? HIGH : LOW);
    delayMicroseconds(1);
    digitalWrite(kTouchSck, HIGH);
    delayMicroseconds(1);
    in = static_cast<uint8_t>((in << 1) | (digitalRead(kTouchMiso) == HIGH ? 1 : 0));
    digitalWrite(kTouchSck, LOW);
  }
  return in;
}

// One 12-bit XPT2046 conversion. 0xB1/0xC1 measure pressure (Z1/Z2),
// 0xD1 is X, 0x91 is Y; the final 0xD0 powers the ADC down between reads.
uint16_t xptRead(uint8_t command) {
  xptTransfer(command);
  const uint16_t hi = xptTransfer(0);
  const uint16_t lo = xptTransfer(0);
  return static_cast<uint16_t>(((hi << 8) | lo) >> 3) & 0x0FFF;
}

// Raw (ADC) position of a firm press, averaged; false when not pressed.
bool readRaw(int& rawX, int& rawY) {
  if (digitalRead(kTouchIrq) == HIGH) return false;  // IRQ is low while pressed
  digitalWrite(kTouchCs, LOW);
  const int z = 4095 + xptRead(0xB1) - xptRead(0xC1);
  xptRead(0xD1);  // first sample after a mux change is noisy; discard
  int sumX = 0, sumY = 0;
  for (int i = 0; i < 4; ++i) { sumX += xptRead(0xD1); sumY += xptRead(0x91); }
  xptRead(0xD0);
  digitalWrite(kTouchCs, HIGH);
  if (z < 150) return false;  // too light: noise, not a finger
  rawX = sumX / 4;
  rawY = sumY / 4;
  return true;
}

// ---------------------------------------------------------------- calibration
// Screen position of the four calibration crosshairs (inset from the edges).
constexpr int kCalInset = 24;
constexpr int kCalLeft = kCalInset, kCalRight = kWidth - 1 - kCalInset;
constexpr int kCalTop = kCalInset, kCalBottom = kHeight - 1 - kCalInset;

struct TouchCalibration {
  uint32_t magic = 0x43414C31UL;  // 'CAL1'
  int16_t left = 200, right = 3700;  // raw value at kCalLeft / kCalRight
  int16_t top = 240, bottom = 3800;  // raw value at kCalTop / kCalBottom
  uint8_t swapAxes = 0;              // 1: raw Y follows screen X
  uint8_t reserved[3] = {};
};
TouchCalibration calibration;  // defaults: generic CYD values until calibrated
bool calibrationSaved = false;

void loadCalibration() {
  Preferences prefs;
  if (!prefs.begin("wdghud", true)) return;
  TouchCalibration stored;
  const bool ok = prefs.getBytesLength("touchCal") == sizeof(stored) &&
                  prefs.getBytes("touchCal", &stored, sizeof(stored)) == sizeof(stored);
  prefs.end();
  if (!ok || stored.magic != TouchCalibration{}.magic ||
      abs(stored.right - stored.left) < 800 || abs(stored.bottom - stored.top) < 800) return;
  calibration = stored;
  calibrationSaved = true;
}

void saveCalibration() {
  Preferences prefs;
  if (!prefs.begin("wdghud", false)) return;
  calibrationSaved = prefs.putBytes("touchCal", &calibration, sizeof(calibration)) ==
                     sizeof(calibration);
  prefs.end();
}

void toScreen(int rawX, int rawY, int& x, int& y) {
  const int a = calibration.swapAxes ? rawY : rawX;
  const int b = calibration.swapAxes ? rawX : rawY;
  x = constrain(map(a, calibration.left, calibration.right, kCalLeft, kCalRight), 0, kWidth - 1);
  y = constrain(map(b, calibration.top, calibration.bottom, kCalTop, kCalBottom), 0, kHeight - 1);
}

// Waits for one steady press and its release; false after 30 s with none.
bool captureCalibrationPoint(int& rawX, int& rawY) {
  const uint32_t started = millis();
  // A finger still down from the previous point must lift first.
  while (readRaw(rawX, rawY)) { if (millis() - started > 30000UL) return false; delay(20); }
  delay(150);
  long sumX = 0, sumY = 0;
  int samples = 0;
  while (samples < 12) {
    if (millis() - started > 30000UL) return false;
    int rx, ry;
    if (readRaw(rx, ry)) { sumX += rx; sumY += ry; ++samples; }
    else if (samples) { samples = 0; sumX = sumY = 0; }  // lifted too early: retry
    delay(15);
  }
  rawX = static_cast<int>(sumX / samples);
  rawY = static_cast<int>(sumY / samples);
  return true;
}

bool runCalibration() {
  const int targetX[4] = {kCalLeft, kCalRight, kCalLeft, kCalRight};
  const int targetY[4] = {kCalTop, kCalTop, kCalBottom, kCalBottom};
  int rawX[4], rawY[4];
  for (int i = 0; i < 4; ++i) {
    drawTouchCalibrationTarget(targetX[i], targetY[i], i + 1, 4);
    if (!captureCalibrationPoint(rawX[i], rawY[i])) {
      Serial.println("TOUCH calibration timed out; previous calibration kept");
      return false;
    }
    Serial.printf("TOUCH cal point %d raw=%d,%d\n", i + 1, rawX[i], rawY[i]);
  }
  // Which raw axis changes when moving right along the top row?
  const bool swap = abs(rawY[1] - rawY[0]) > abs(rawX[1] - rawX[0]);
  auto a = [&](int i) { return swap ? rawY[i] : rawX[i]; };
  auto b = [&](int i) { return swap ? rawX[i] : rawY[i]; };
  TouchCalibration next;
  next.swapAxes = swap ? 1 : 0;
  next.left = static_cast<int16_t>((a(0) + a(2)) / 2);
  next.right = static_cast<int16_t>((a(1) + a(3)) / 2);
  next.top = static_cast<int16_t>((b(0) + b(1)) / 2);
  next.bottom = static_cast<int16_t>((b(2) + b(3)) / 2);
  if (abs(next.right - next.left) < 800 || abs(next.bottom - next.top) < 800) {
    Serial.println("TOUCH calibration rejected (taps too close together)");
    return false;
  }
  calibration = next;
  saveCalibration();
  int rx, ry;
  while (readRaw(rx, ry)) delay(20);  // the last crosshair's press is not a tap
  Serial.printf("TOUCH calibrated swap=%d x=%d..%d y=%d..%d saved=%d\n", next.swapAxes,
                next.left, next.right, next.top, next.bottom, calibrationSaved ? 1 : 0);
  return true;
}

bool calibrationRequested = false;

// ---------------------------------------------------------------- taps
uint32_t lastTouchActivityMs = 0;

void backToGrid(Navigation& nav) {
  nav.screen = nav.screen == SCREEN_DETAIL && nav.detailFrom5x5 ? SCREEN_5X5 : SCREEN_3X3;
  nav.detailFrom5x5 = false;
  nav.detailPage = 0;
}

bool backTapped(int x, int y) { return inside(x, y, kBackX - 10, 0, kWidth - kBackX + 10, kBackH + 12); }

// Returns true when the screen should be redrawn.
bool handleTap(Navigation& nav, int x, int y) {
  switch (nav.screen) {
    case SCREEN_3X3:
    case SCREEN_5X5: {
      if (x >= kSideX - 4) {
        // The three side buttons split the lower strip with no dead gaps.
        if (y < kSideButtonY[0] - 6) return false;
        const int i = y < kSideButtonY[1] - 2 ? 0 : y < kSideButtonY[2] - 2 ? 1 : 2;
        if (i == 0) nav.screen = nav.screen == SCREEN_3X3 ? SCREEN_5X5 : SCREEN_3X3;
        else if (i == 1) nav.screen = SCREEN_CARD;
        else nav.screen = SCREEN_SETTINGS;
        return true;
      }
      if (nav.screen == SCREEN_3X3) {
        const int col = min(2, max(0, (x - kGrid3Origin) / kGrid3Pitch));
        const int row = min(2, max(0, (y - kGrid3Origin) / kGrid3Pitch));
        nav.selectedSector = sectorIndexForGridPosition(row * 3 + col);
        nav.detailFrom5x5 = false;
      } else {
        const int col = min(4, max(0, (x - kGrid5Origin) / kGrid5Pitch));
        const int row = min(4, max(0, (y - kGrid5Origin) / kGrid5Pitch));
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
      // The gang name opens GANG; any other tap returns to the grid.
      if (y >= kOperatorGangY - 6 && y < kOperatorGangY + kOperatorGangH + 6) nav.screen = SCREEN_TEAM;
      else backToGrid(nav);
      return true;
    case SCREEN_TEAM:
      nav.screen = SCREEN_CARD;  // any tap returns to OPERATOR
      return true;
    case SCREEN_SETTINGS:
    case SCREEN_VISUALIZER_SETTINGS: {
      if (backTapped(x, y)) { backToGrid(nav); return true; }
      if (y >= kCalibrateY - 6) { calibrationRequested = true; return false; }
      const int i = x < kChoiceX[1] - 4 ? 0 : x < kChoiceX[2] - 4 ? 1 : 2;
      if (y >= kBrightnessRowY - 8 && y < kBrightnessRowY + kChoiceH + 8) {
        setSettingsBrightnessLevel(static_cast<uint8_t>(i));
      } else if (y >= kStaleRowY - 8 && y < kStaleRowY + kChoiceH + 6) {
        static const uint16_t minutes[3] = {30, 60, 240};
        selectStaleIntervalMinutes(minutes[i]);
      }
      return false;  // only the changed buttons repaint
    }
  }
  return false;
}
}  // namespace

void initializeTouch() {
  pinMode(kTouchCs, OUTPUT);
  digitalWrite(kTouchCs, HIGH);
  pinMode(kTouchIrq, INPUT);
  pinMode(kTouchSck, OUTPUT);
  digitalWrite(kTouchSck, LOW);
  pinMode(kTouchMosi, OUTPUT);
  pinMode(kTouchMiso, INPUT);  // GPIO39 is input-only, no pull-up
  loadCalibration();
  Serial.printf("CYD XPT2046 touch ready (calibration %s)\n",
                calibrationSaved ? "saved" : "default");
  // First boot on this board: calibrate before the HUD is drawn.
  if (!calibrationSaved) runCalibration();
}

uint32_t touchLastActivityMs() { return lastTouchActivityMs; }

bool touchFingerDown() {
  static uint32_t lastReadAt = 0;
  static bool lastDown = false;
  const uint32_t now = millis();
  if (now - lastReadAt < 50) return lastDown;
  lastReadAt = now;
  int rx, ry;
  lastDown = readRaw(rx, ry);
  return lastDown;
}

void pollTouch(Navigation& navigation) {
  static int steady = 0, releasedPolls = 3;
  static bool acted = false;
  static int lastRawX = 0, lastRawY = 0;
  static long sumX = 0, sumY = 0;
  static uint32_t lastPollAt = 0;
  const uint32_t now = millis();
  if (now - lastPollAt < 20) return;
  lastPollAt = now;

  int rawX, rawY;
  if (!readRaw(rawX, rawY)) {
    // Three empty polls (60 ms) count as a real release.
    if (++releasedPolls >= 3) { acted = false; steady = 0; sumX = sumY = 0; }
    return;
  }
  lastTouchActivityMs = now;
  releasedPolls = 0;
  if (acted) return;  // still the same press

  // Steady: within ~3 px of the previous sample. A finger still settling on
  // the panel restarts the count.
  if (steady && (abs(rawX - lastRawX) > 60 || abs(rawY - lastRawY) > 60)) {
    steady = 0; sumX = sumY = 0;
  }
  lastRawX = rawX; lastRawY = rawY;
  sumX += rawX; sumY += rawY;
  if (++steady < 3) return;

  acted = true;
  const int avgX = static_cast<int>(sumX / steady), avgY = static_cast<int>(sumY / steady);
  int x, y;
  toScreen(avgX, avgY, x, y);
  Serial.printf("TOUCH raw=%d,%d -> %d,%d screen=%d\n", avgX, avgY, x, y,
                static_cast<int>(navigation.screen));
  if (handleTap(navigation, x, y)) showScreen(navigation);
  if (calibrationRequested) {
    calibrationRequested = false;
    runCalibration();
    showScreen(navigation);
  }
}
