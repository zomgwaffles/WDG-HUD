// CYD (ESP32-2432S028R, 2-USB revision) implementation of Display.h.
// Panel: ILI9341 by default; the cyd-st7789 build selects ST7789.
//
// The watch's Display.cpp is drawn for a 410x502 portrait AMOLED. This file
// shows the same data on a 320x240 landscape panel: the sector grid on the
// left, a status/button column on the right, and full-screen pages for Sector
// Intel, Operator, Gang and Settings. The data itself (BLE packets, the 25-
// sector cache, account-scoped storage) is the shared watch code, unchanged.
//
// Kept identical to the watch on purpose: NVS keys ("wdghud" namespace), the
// gang-summary record format, and when the phone is asked for a fresh profile
// or gang. Differences: no RTC (the clock runs from the phone's TIME packet),
// no battery gauge, no microphone visualizer, and buttons instead of swipes,
// since a resistive panel is poor at swipes.
#include <Arduino.h>
#include <Preferences.h>
#include <stddef.h>
#include <math.h>
#include "Arduino_GFX_Library.h"
#include "Display.h"
#include "SectorModel.h"
#include "BleTransport.h"
#include "LastGoodStore.h"
#include "CydStore.h"
#include "AccountScopedStore.h"
#include "GeoSectorCache.h"
#include "IdleAudio.h"
#include "GangNameLayout.h"
#include "CydLayout.h"

extern int getScanProgress();
extern bool live3x3Data;
extern int liveLevelNumbers[9][3];
extern int liveLevelCounts[9][3];
extern int liveRawLevels[9][256];
void requestOperatorProfile();  // BleTransport.cpp

using namespace cyd;

namespace {
constexpr uint16_t BG = 0x0000, PANEL = 0x1082, WHITE = 0xFFFF;
constexpr uint16_t GREY = 0x8410, RED_AP = 0xF800, ORANGE_AP = 0xFD20;
constexpr uint16_t YELLOW_AP = 0xFFE0, CYAN_AP = 0x07FF, GREEN_OK = 0x07E0;
// H8.46 cyberpunk theme: neon cyan with a hot magenta accent, faint scanlines.
constexpr uint16_t ACCENT = 0xF81F, SCAN = 0x0844;
// H8.43: labels and rules in the HUD's cyan family instead of mid grey.
constexpr uint16_t LABEL = 0x8EFF, RULE = 0x2B2F;

// H8.45: a saturated, full-brightness version of a color. Greys (little
// spread between channels) are returned as they are.
uint16_t vivid(uint16_t c) {
  int r = ((c >> 11) & 31) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
  const int hi = max(r, max(g, b)), lo = min(r, min(g, b));
  if (hi - lo < 24 || hi == 0) return c;
  auto boost = [hi](int v) {
    v = v * 255 / hi;                  // brightest channel to full
    v = 255 - (255 - v) * 5 / 4;       // push the others away from it
    return v < 0 ? 0 : v;
  };
  r = boost(r); g = boost(g); b = boost(b);
  return static_cast<uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

// Same ten AP hardness tier colors as the watch (H8.47: not made vivid).
uint16_t tierColor(int tier) {
  switch (tier) {
    case 1: return 0x7CD6;
    case 2: return 0x06FE;
    case 3: return 0x2F4E;
    case 4: return 0xFF05;
    case 5: return 0xFC85;
    case 6: return 0xF9E8;
    case 7: return 0xFA36;
    case 8: return 0xB35F;
    case 9: return 0x7ABF;
    case 10: return WHITE;
    default: return GREY;
  }
}

Arduino_DataBus* bus = new Arduino_ESP32SPI(kLcdDc, kLcdCs, kLcdSck, kLcdMosi,
                                            kLcdMiso, HSPI);
#ifdef CYD_PANEL_ILI9341
Arduino_GFX* gfx = new Arduino_ILI9341(bus, GFX_NOT_DEFINED, 1 /* landscape */,
#ifdef CYD_PANEL_IPS
                                       true
#else
                                       false
#endif
                                       );
#else
Arduino_GFX* gfx = new Arduino_ST7789(bus, GFX_NOT_DEFINED, 1 /* landscape */,
#ifdef CYD_PANEL_IPS
                                      true,
#else
                                      false,
#endif
                                      240, 320);
#endif

const Navigation* activeNavigation = nullptr;

// ---------------------------------------------------------------- account data
struct OperatorProfileData {
  char username[21] = {};
  char gang[97] = {};
  uint32_t wifi = 0, ble = 0, total = 0, badges = 0;
  bool valid = false, refreshing = false, failed = false;
  uint32_t requestedAtMs = 0;
};
OperatorProfileData operatorProfile;
char activityRank[16] = "--";
int activityDays30 = -1;

struct TeamScreenData {
  char name[97] = {};
  int32_t rank = -1, wifi = -1, ble = -1, total = -1, credits = -1;
  uint32_t memberCount = 0;
  uint16_t teamColor = CYAN_AP;
  bool valid = false, noTeam = false, refreshing = false, failed = false;
} teamScreen;

// Byte-for-byte the watch's saved gang record (see Display.cpp, G5A46).
struct SavedGangSummary {
  uint32_t magic = 0x57444746UL;  // WDGF
  uint16_t version = 1;
  uint16_t bytes = sizeof(SavedGangSummary);
  char name[97] = {};
  int32_t rank = -1, wifi = -1, ble = -1, total = -1, credits = -1;
  uint32_t members = 0;
  uint16_t color = CYAN_AP;
  uint8_t state = 0;  // 1 = known gang, 2 = confirmed no gang
  uint8_t reserved = 0;
  uint32_t checksum = 0;
};
SavedGangSummary lastSavedGang;
bool haveSavedGang = false;

uint32_t gangChecksum(const SavedGangSummary& v) {
  const auto* bytes = reinterpret_cast<const uint8_t*>(&v);
  uint32_t hash = 2166136261UL;
  for (size_t i = 0; i < offsetof(SavedGangSummary, checksum); ++i)
    hash = (hash ^ bytes[i]) * 16777619UL;
  return hash;
}
void saveGangSummary(bool isNoGang = false) {
  SavedGangSummary current{};
  current.state = isNoGang ? 2 : 1;
  if (!isNoGang) {
    if (!teamScreen.valid || !teamScreen.name[0]) return;
    snprintf(current.name, sizeof(current.name), "%s", teamScreen.name);
    current.rank = teamScreen.rank; current.wifi = teamScreen.wifi;
    current.ble = teamScreen.ble; current.total = teamScreen.total;
    current.credits = teamScreen.credits; current.members = teamScreen.memberCount;
    current.color = teamScreen.teamColor;
  }
  current.checksum = gangChecksum(current);
  if (haveSavedGang && memcmp(&lastSavedGang, &current, sizeof(current)) == 0) return;
  bool saved = false;
  if (wdg::accountScopedStore.enabled()) {
    saved = wdg::accountScopedStore.saveGang(&current, sizeof(current));
  } else {
    Preferences prefs;
    if (!prefs.begin("wdghud", false)) return;
    saved = prefs.putBytes("gangSummary", &current, sizeof(current)) == sizeof(current);
    prefs.end();
  }
  if (saved) { lastSavedGang = current; haveSavedGang = true; }
}
void loadGangSummary() {
  SavedGangSummary restored{};
  bool readOk = false;
  if (wdg::accountScopedStore.enabled()) {
    readOk = wdg::accountScopedStore.loadGang(&restored, sizeof(restored));
  } else {
    Preferences prefs;
    if (!prefs.begin("wdghud", true)) return;
    const bool lengthOk = prefs.getBytesLength("gangSummary") == sizeof(restored);
    readOk = lengthOk &&
             prefs.getBytes("gangSummary", &restored, sizeof(restored)) == sizeof(restored);
    prefs.end();
  }
  if (!readOk || restored.magic != 0x57444746UL || restored.version != 1 ||
      restored.bytes != sizeof(restored) || restored.checksum != gangChecksum(restored) ||
      (restored.state != 1 && restored.state != 2) ||
      restored.members > 5000 || restored.rank < -1 || restored.rank > 999999 ||
      !memchr(restored.name, '\0', sizeof(restored.name)) ||
      (restored.state == 1 && restored.name[0] == '\0')) return;
  lastSavedGang = restored; haveSavedGang = true;
  if (restored.state == 2) { teamScreen.noTeam = true; return; }
  snprintf(teamScreen.name, sizeof(teamScreen.name), "%s", restored.name);
  teamScreen.rank = restored.rank; teamScreen.wifi = restored.wifi;
  teamScreen.ble = restored.ble; teamScreen.total = restored.total;
  teamScreen.credits = restored.credits; teamScreen.memberCount = restored.members;
  teamScreen.teamColor = restored.color; teamScreen.valid = true;
}

void formatCount(uint32_t value, char (&out)[20]) {
  char digits[12];
  snprintf(digits, sizeof(digits), "%lu", static_cast<unsigned long>(value));
  const size_t length = strlen(digits);
  size_t j = 0;
  for (size_t i = 0; i < length && j + 1 < sizeof(out); ++i) {
    if (i && (length - i) % 3 == 0 && j + 1 < sizeof(out)) out[j++] = ' ';
    out[j++] = digits[i];
  }
  out[j] = 0;
}

// ---------------------------------------------------------------- settings
// Backlight PWM on GPIO21; same LOW/MED/HIGH steps and NVS keys as the watch.
constexpr uint8_t kBrightnessSteps[3] = {0x50, 0xA8, 0xFF};
uint8_t brightnessLevel = 1;
bool panelAsleep = false;
constexpr uint16_t kStaleDefaultMinutes = 60;
uint16_t staleIntervalMinutes = kStaleDefaultMinutes;

void applyBrightness() {
  ledcWrite(kBacklight, panelAsleep ? 0 : kBrightnessSteps[brightnessLevel]);
}
void loadSettings() {
  Preferences prefs;
  if (!prefs.begin("wdghud", true)) return;
  const uint8_t stored = prefs.getUChar("brightnessRaw", kBrightnessSteps[1]);
  const uint16_t stale = prefs.getUShort("staleMinutes", kStaleDefaultMinutes);
  prefs.end();
  unsigned best = 256;
  for (uint8_t i = 0; i < 3; ++i) {
    const unsigned d = stored > kBrightnessSteps[i] ? stored - kBrightnessSteps[i]
                                                     : kBrightnessSteps[i] - stored;
    if (d < best) { best = d; brightnessLevel = i; }
  }
  staleIntervalMinutes = (stale == 30 || stale == 60 || stale == 240) ? stale
                                                                     : kStaleDefaultMinutes;
}

// ---------------------------------------------------------------- clock
// No RTC on the CYD: keep the phone's local time as seconds-of-day at a
// millis() anchor. Lost on reboot until the phone sends TIME again.
bool clockValid = false;
uint32_t clockSecondsOfDay = 0;
uint32_t clockAnchorMs = 0;

bool readClock(uint8_t& hours, uint8_t& minutes) {
  if (!clockValid) return false;
  const uint32_t secs = (clockSecondsOfDay + (millis() - clockAnchorMs) / 1000UL) % 86400UL;
  hours = static_cast<uint8_t>(secs / 3600UL);
  minutes = static_cast<uint8_t>((secs / 60UL) % 60UL);
  return true;
}

// ---------------------------------------------------------------- drawing helpers
void textAt(int x, int y, const char* s, uint8_t size, uint16_t color) {
  gfx->setTextWrap(false);
  gfx->setTextSize(size);
  gfx->setTextColor(color);
  gfx->setCursor(x, y);
  gfx->print(s);
}
int textWidth(const char* s, uint8_t size) { return static_cast<int>(strlen(s)) * 6 * size; }
void textCentered(int centerX, int y, const char* s, uint8_t size, uint16_t color) {
  textAt(centerX - textWidth(s, size) / 2, y, s, size, color);
}
// Largest built-in font size (max 3) at which s fits in width pixels.
uint8_t fitSize(const char* s, int width, uint8_t largest = 3) {
  for (uint8_t size = largest; size > 1; --size)
    if (textWidth(s, size) <= width) return size;
  return 1;
}

// RGB565 at [percent] brightness: a dark tint of a color for panels and glows.
uint16_t dimColor(uint16_t c, int percent) {
  const int r = ((c >> 11) & 31) * percent / 100, g = ((c >> 5) & 63) * percent / 100,
            b = (c & 31) * percent / 100;
  return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

// ---------------------------------------------------------------- H8.46 theme
// Black with a faint scanline on every third row, like an old CRT. Every
// clear goes through clearArea so partial repaints keep the lines aligned.
void scanlines(int x, int y, int w, int h) {
  for (int row = y + (3 - y % 3) % 3; row < y + h; row += 3) gfx->drawFastHLine(x, row, w, SCAN);
}
void clearArea(int x, int y, int w, int h) {
  gfx->fillRect(x, y, w, h, BG);
  scanlines(x, y, w, h);
}

// Chamfered box: the top-right and bottom-left corners cut at 45 degrees.
void chamferOutline(int x, int y, int w, int h, int c, uint16_t color) {
  gfx->drawFastHLine(x, y, w - c, color);
  gfx->drawLine(x + w - 1 - c, y, x + w - 1, y + c, color);
  gfx->drawFastVLine(x + w - 1, y + c, h - c, color);
  gfx->drawFastHLine(x + c, y + h - 1, w - c, color);
  gfx->drawLine(x, y + h - 1 - c, x + c, y + h - 1, color);
  gfx->drawFastVLine(x, y, h - c, color);
}
void chamferFill(int x, int y, int w, int h, int c, uint16_t color) {
  gfx->fillRect(x, y + c, w, h - 2 * c, color);
  for (int i = 0; i < c; ++i) {
    gfx->drawFastHLine(x, y + i, w - c + i, color);
    gfx->drawFastHLine(x + c - i, y + h - 1 - i, w - c + i, color);
  }
}
// Neon frame: a dark tinted body, a two-pixel bright edge and a dim inner glow.
void neonPanel(int x, int y, int w, int h, int c, uint16_t color, int tint = 14) {
  chamferFill(x, y, w, h, c, dimColor(color, tint));
  chamferOutline(x, y, w, h, c, color);
  chamferOutline(x + 1, y + 1, w - 2, h - 2, c, color);
  chamferOutline(x + 2, y + 2, w - 4, h - 4, c, dimColor(color, 40));
}
// The cut top-right corner filled in: a small colored flag.
void cornerFlag(int x, int y, int w, int c, uint16_t color) {
  gfx->fillTriangle(x + w - 1 - c, y, x + w - 1, y, x + w - 1, y + c, color);
}
// A label sitting on a frame's top edge, like a fieldset legend.
void legend(int x, int y, const char* text, uint16_t color) {
  gfx->fillRect(x - 3, y - 4, textWidth(text, 1) + 6, 9, BG);
  textAt(x, y - 3, text, 1, color);
}
// Chromatic split: magenta a pixel left, cyan a pixel right, the text on top.
void glitchText(int x, int y, const char* s, uint8_t size, uint16_t color) {
  const int o = size >= 3 ? 2 : 1;
  textAt(x - o, y, s, size, ACCENT);
  textAt(x + o, y, s, size, CYAN_AP);
  textAt(x, y, s, size, color);
}
void glitchCentered(int cx, int y, const char* s, uint8_t size, uint16_t color) {
  glitchText(cx - textWidth(s, size) / 2, y, s, size, color);
}
// Diagonal warning stripes in a w x h strip.
void hazardStripes(int x, int y, int w, int h, uint16_t color) {
  gfx->startWrite();
  for (int r = 0; r < h; ++r)
    for (int c = 0; c < w; ++c)
      gfx->writePixel(x + c, y + r, ((c + r) / 3) % 2 ? BG : color);
  gfx->endWrite();
}

void drawButton(int x, int y, int w, int h, const char* label, bool selected = false) {
  gfx->fillRect(x, y, w, h, BG);
  if (selected) {
    chamferFill(x, y, w, h, 7, CYAN_AP);
  } else {
    neonPanel(x, y, w, h, 7, CYAN_AP, 10);
    gfx->fillRect(x + 5, y + h - 6, 3, 3, ACCENT);  // small magenta status pip
  }
  const uint8_t size = fitSize(label, w - 8, 2);
  textCentered(x + w / 2, y + (h - 8 * size) / 2, label, size, selected ? BG : WHITE);
}

// Slanted cyan title tab, magenta slashes, a tick-marked rule underneath.
void drawPageHeader(const char* title, bool back = true) {
  clearArea(0, 0, kWidth, kHeight);
  const int tabW = textWidth(title, 2) + 20;
  for (int r = 0; r < 26; ++r) gfx->drawFastHLine(0, 2 + r, tabW + (25 - r) / 2, CYAN_AP);
  textAt(8, 8, title, 2, BG);
  for (int k = 0; k < 3; ++k)
    for (int t = 0; t < 2; ++t)
      gfx->drawLine(tabW + 20 + k * 7 + t, 27, tabW + 32 + k * 7 + t, 3, ACCENT);
  gfx->drawFastHLine(0, 31, kWidth, CYAN_AP);
  gfx->drawFastHLine(0, 32, kWidth, dimColor(CYAN_AP, 35));
  for (int x = tabW + 60; x < kWidth; x += 8) gfx->drawFastVLine(x, 28, 3, dimColor(CYAN_AP, 50));
  if (back) drawButton(kBackX, kBackY, kBackW, kBackH, "BACK");
}

// ---------------------------------------------------------------- grid tiles
// Corner cut of a grid tile; the hardest-tier flag fills it (H8.59: not for T1).
int tileCut(int size) { return size > 60 ? 10 : 6; }
void tileFrame(int x, int y, int size, uint16_t edge) {
  // H8.45 vivid gang color; H8.46 chamfered neon frame on a tint of it.
  edge = vivid(edge);
  clearArea(x, y, size, size);
  neonPanel(x, y, size, size, tileCut(size), edge, 16);
}
// No data: dim yellow hazard hatching behind the question mark.
void unknownTile(int x, int y, int size) {
  clearArea(x, y, size, size);
  const uint16_t hatch = dimColor(YELLOW_AP, 22);
  for (int d = 6; d < 2 * size - 2; d += 9) {
    const int x0 = x + min(d, size - 1), y0 = y + max(0, d - (size - 1));
    const int x1 = x + max(0, d - (size - 1)), y1 = y + min(d, size - 1);
    gfx->drawLine(x0, y0, x1, y1, hatch);
  }
  chamferOutline(x, y, size, size, tileCut(size), dimColor(YELLOW_AP, 60));
  const uint8_t q = size > 60 ? 3 : 2;
  const int qy = y + size / 2 - 4 * q - (size > 60 ? 6 : 2);
  gfx->fillRect(x + size / 2 - 3 * q - 2, qy - 2, 6 * q + 4, 8 * q + 4, BG);
  textCentered(x + size / 2, qy, "?", q, YELLOW_AP);
  if (size > 60) {
    gfx->fillRect(x + size / 2 - 23, y + size - 20, 46, 11, BG);
    textCentered(x + size / 2, y + size - 18, "NO DATA", 1, YELLOW_AP);
  }
}

// WDGWars my-losses level for a grid slot (0 none .. 4 = 500+), looked up by
// the slot's absolute sector around the cache's current GPS center.
uint8_t lossLevelForSlot(int slot, int side) {
  int32_t north = 0, east = 0;
  if (!geoCacheDisplayCenter(north, east)) return 0;
  const int half = side / 2;
  return lossLevelAt(north + half - slot / side, east + slot % side - half);
}
// H8.56: skirmish severity is the number of pips, not the colour. The four
// loss levels (25+, 50+, 100+, 500+ APs lost) fold into three: one pip for
// 25+, two for 100+, three for 500+.
// Sector Intel's loss panel keeps the phone's four colours (H8.60):
// grey 25+, yellow 50+, orange 100+, red 500+.
uint16_t lossColor(uint8_t level) {
  switch (level) {
    case 1: return GREY;
    case 2: return YELLOW_AP;
    case 3: return ORANGE_AP;
    case 4: return RED_AP;
    default: return 0;
  }
}
uint8_t lossMarkCount(uint8_t level) {
  switch (level) {
    case 1: case 2: return 1;
    case 3: return 2;
    case 4: return 3;
    default: return 0;
  }
}
// H8.58: white down-pointing pips centred under the AP total, in the gap
// between the total and the tier lines (3x3) or the centre bar (5x5).
void drawLossMarker(int x, int y, int tileSize, uint8_t level) {
  const uint8_t marks = lossMarkCount(level);
  if (!marks) return;
  const bool big = tileSize > 60;
  const int w = big ? 9 : 7, h = 5, gap = big ? 3 : 2;
  const int top = y + (big ? 27 : 28);  // 3x3 total ends at y+24, 5x5 at y+25
  const int rowW = marks * w + (marks - 1) * gap;
  for (uint8_t i = 0; i < marks; ++i) {
    const int left = x + (tileSize - rowW) / 2 + i * (w + gap);
    gfx->fillTriangle(left, top, left + w - 1, top, left + (w - 1) / 2, top + h - 1, WHITE);
  }
}

// The sector Sector Intel is showing, as an absolute sector id.
bool inspectedSector(int32_t& north, int32_t& east) {
  if (!activeNavigation || !geoCacheDisplayCenter(north, east)) return false;
  const bool from5x5 = activeNavigation->detailFrom5x5;
  const int slot = from5x5 ? activeNavigation->selectedSector5x5 : activeNavigation->selectedSector;
  const int side = from5x5 ? 5 : 3, half = side / 2;
  if (slot < 0 || slot >= side * side) return false;
  north += half - slot / side;
  east += slot % side - half;
  return true;
}

// "2H AGO", as the phone shows it.
void lossAgeLabel(int32_t seconds, char* out, size_t cap) {
  if (seconds < 60) snprintf(out, cap, "%ldS AGO", static_cast<long>(seconds));
  else if (seconds < 3600) snprintf(out, cap, "%ldM AGO", static_cast<long>(seconds / 60));
  else if (seconds < 86400) snprintf(out, cap, "%ldH AGO", static_cast<long>(seconds / 3600));
  else snprintf(out, cap, "%ldD AGO", static_cast<long>(seconds / 86400));
}

int tile3X(int slot) { return kGrid3Origin + (slot % 3) * kGrid3Pitch; }
int tile3Y(int slot) { return kGrid3Origin + (slot / 3) * kGrid3Pitch; }
int tile5X(int slot) { return kGrid5Origin + (slot % 5) * kGrid5Pitch; }
int tile5Y(int slot) { return kGrid5Origin + (slot / 5) * kGrid5Pitch; }

void drawViewportTile(int index) {
  const auto& snapshot = currentViewport();
  if (!snapshot.valid || index < 0 || index >= 9) return;
  const auto& tile = snapshot.tiles[index];
  const int x = tile3X(index), y = tile3Y(index);
  if (tile.state == wdg::TileState::Unknown) { unknownTile(x, y, kGrid3Tile); return; }
  tileFrame(x, y, kGrid3Tile, GREY);
  char count[20];
  snprintf(count, sizeof(count), "%ld", static_cast<long>(tile.total));
  textCentered(x + kGrid3Tile / 2, y + 22, count, 2, WHITE);  // same size as every 3x3 total
  textCentered(x + kGrid3Tile / 2, y + 52, "CACHED", 1, CYAN_AP);
}

void draw3x3Tile(int index) {
  const int x = tile3X(index), y = tile3Y(index);
  if (!geoCacheTileAvailable(index)) { unknownTile(x, y, kGrid3Tile); return; }
  const SectorData& s = sectors3x3[index];
  tileFrame(x, y, kGrid3Tile, s.territoryColor);

  // Hardest tier present: small square tucked into the top-right corner, as
  // on the watch, clear of a centered five-digit total.
  int hardest = 0;
  for (int tier = 1; tier <= 10; ++tier)
    if (liveTierCounts[index][tier] > 0) hardest = tier;
  if (hardest > 1) cornerFlag(x, y, kGrid3Tile, tileCut(kGrid3Tile), tierColor(hardest));

  // One size per line type on every tile, whatever the digit count: totals
  // large (six digits still fit in 72 px), tier lines small.
  char total[20];
  snprintf(total, sizeof(total), "%d", s.total);
  textCentered(x + kGrid3Tile / 2, y + 9, total, 2, WHITE);

  for (int slot = 0; slot < 3; ++slot) {
    const int tier = liveLevelNumbers[index][slot];
    if (tier <= 0) continue;
    char line[24];
    snprintf(line, sizeof(line), "T%d:%d", tier, liveLevelCounts[index][slot]);
    textCentered(x + kGrid3Tile / 2, y + 33 + slot * 13, line, 1, tierColor(tier));
  }
  drawLossMarker(x, y, kGrid3Tile, lossLevelForSlot(index, 3));
}

void draw5x5Tile(int slot) {
  const int x = tile5X(slot), y = tile5Y(slot);
  SectorData data{};
  int32_t tiers[11] = {};
  if (!geoCacheRead5x5(slot, &data, nullptr, tiers)) { unknownTile(x, y, kGrid5Tile); return; }
  tileFrame(x, y, kGrid5Tile, data.territoryColor);
  // H8.48: no tier line (the most common tier was nearly always T1). The
  // hardest tier present fills the cut corner, as on the 3x3.
  int hardest = 0;
  for (int tier = 1; tier <= 10; ++tier)
    if (tiers[tier] > 0) hardest = tier;
  if (hardest > 1) cornerFlag(x, y, kGrid5Tile, tileCut(kGrid5Tile), tierColor(hardest));
  char total[18];
  snprintf(total, sizeof(total), "%d", data.total);
  textCentered(x + kGrid5Tile / 2, y + 18, total, 1, WHITE);  // one size: 5x5 fits 6 digits
  if (slot == 12)  // you are here: a magenta bar along the foot of the center tile
    gfx->fillRect(x + kGrid5Tile / 2 - 7, y + kGrid5Tile - 7, 14, 2, ACCENT);
  drawLossMarker(x, y, kGrid5Tile, lossLevelForSlot(slot, 5));
}

// Dirty-tile tracking, as on the watch: new cache records repaint only the
// tiles whose content changed.
constexpr uint64_t kHashBasis = 14695981039346656037ULL;
uint64_t mix(uint64_t h, uint32_t v) { return (h ^ v) * 1099511628211ULL; }
uint64_t signature3x3[9] = {}, signature5x5[25] = {};
bool signature3x3Ready = false, signature5x5Ready = false;
bool last3x3Live = false, last5x5Live = false;
bool last3x3Viewport = false, last5x5Viewport = false;

uint64_t fingerprint3x3(int slot) {
  uint64_t h = mix(kHashBasis, geoCacheTileAvailable(slot) ? 1U : 0U);
  if (!geoCacheTileAvailable(slot)) return h;
  const SectorData& s = sectors3x3[slot];
  h = mix(h, static_cast<uint32_t>(s.total));
  h = mix(h, s.territoryColor);
  for (int tier = 1; tier <= 10; ++tier) h = mix(h, static_cast<uint32_t>(liveTierCounts[slot][tier]));
  for (int r = 0; r < 3; ++r) {
    h = mix(h, static_cast<uint32_t>(liveLevelNumbers[slot][r]));
    h = mix(h, static_cast<uint32_t>(liveLevelCounts[slot][r]));
  }
  return mix(h, lossLevelForSlot(slot, 3));
}
uint64_t fingerprint5x5(int slot) {
  SectorData sector{};
  int32_t tiers[11] = {};
  const bool available = geoCacheRead5x5(slot, &sector, nullptr, tiers);
  uint64_t h = mix(kHashBasis, available ? 1U : 0U);
  if (!available) return h;
  h = mix(h, static_cast<uint32_t>(sector.total));
  h = mix(h, sector.territoryColor);
  for (int tier = 1; tier <= 10; ++tier) h = mix(h, static_cast<uint32_t>(tiers[tier]));
  return mix(h, lossLevelForSlot(slot, 5));
}

// ---------------------------------------------------------------- side panel
int displayedHeading = 0;  // compass octant, N until the first course while moving
uint32_t consumedBearingSerial = 0;
uint32_t lastHeadingCheckMs = 0;

enum class HudStatus : uint8_t { Initializing, Idle, Checking, Fetching, Synchronizing, Complete };
HudStatus hudStatus = HudStatus::Initializing;
uint32_t statusStarted = 0;
char renderedStatus[24] = "\x01";
int renderedProgress = -2;

bool onGrid() {
  return activeNavigation && (activeNavigation->screen == SCREEN_3X3 ||
                              activeNavigation->screen == SCREEN_5X5);
}

void drawLinkState() {
  const uint32_t age = gpsFixAgeMs();
  const uint16_t gpsColor = age == UINT32_MAX ? GREY : age <= 30000UL ? GREEN_OK
                          : age <= 120000UL ? ORANGE_AP : RED_AP;
  const uint16_t bleColor = bleIsConnected() ? GREEN_OK : RED_AP;
  clearArea(kSideX, 16, kSideW, 12);
  gfx->fillRect(kSideX + 2, 18, 7, 7, gpsColor);
  textAt(kSideX + 12, 18, "GPS", 1, gpsColor);
  gfx->fillRect(kSideX + 40, 18, 7, 7, bleColor);
  textAt(kSideX + 50, 18, "BLE", 1, bleColor);
}

void drawSideClock() {
  clearArea(kSideX, 52, kSideW, 18);
  uint8_t h = 0, m = 0;
  char digits[6];
  const bool valid = readClock(h, m);
  if (valid) snprintf(digits, sizeof(digits), "%02u:%02u", h, m);
  else snprintf(digits, sizeof(digits), "--:--");
  textCentered(kSideX + kSideW / 2, 54, digits, 2, valid ? CYAN_AP : LABEL);
}

void drawHeadingArrow() {
  // Course-over-ground in eight octants; the grid itself stays north-up.
  constexpr int cx = kSideX + kSideW / 2, cy = 88, r = 11;
  clearArea(cx - 14, cy - 14, 29, 29);
  // Compass ring: dim cyan with a magenta north tick.
  gfx->drawCircle(cx, cy, 13, dimColor(CYAN_AP, 35));
  gfx->drawFastVLine(cx, cy - 14, 3, ACCENT);
  gfx->drawFastVLine(cx, cy + 12, 3, dimColor(CYAN_AP, 60));
  gfx->drawFastHLine(cx - 14, cy, 3, dimColor(CYAN_AP, 60));
  gfx->drawFastHLine(cx + 12, cy, 3, dimColor(CYAN_AP, 60));
  const float angle = displayedHeading * 0.785398f;  // 45 degrees
  const float sx = sinf(angle), sy = -cosf(angle);
  const int tipX = cx + static_cast<int>(lroundf(sx * r));
  const int tipY = cy + static_cast<int>(lroundf(sy * r));
  const int baseX = cx - static_cast<int>(lroundf(sx * r * 0.6f));
  const int baseY = cy - static_cast<int>(lroundf(sy * r * 0.6f));
  const int wx = static_cast<int>(lroundf(-sy * r * 0.7f));
  const int wy = static_cast<int>(lroundf(sx * r * 0.7f));
  gfx->fillTriangle(tipX, tipY, baseX + wx, baseY + wy, baseX - wx, baseY - wy, CYAN_AP);
}

void drawPaletteGuide() {
  for (int i = 0; i < 10; ++i) gfx->fillRect(kSideX + 1 + i * 7 + (i > 4 ? 1 : 0), 108, 6, 4, tierColor(i + 1));
}

// One status line plus a progress bar, under the GPS/BLE line.
void statusText(char (&out)[24], int& progress) {
  progress = -1;
  const uint32_t now = millis();
  switch (hudStatus) {
    case HudStatus::Initializing:
      snprintf(out, sizeof(out), "%s", (now / 500) % 2 ? "" : "STARTING");
      break;
    case HudStatus::Checking:
      snprintf(out, sizeof(out), "CHECKING%s", (now / 400) % 2 ? "." : "");
      break;
    case HudStatus::Fetching:
      snprintf(out, sizeof(out), "%s", (now / 500) % 2 ? "" : "SECTOR SCAN");
      break;
    case HudStatus::Synchronizing:
      snprintf(out, sizeof(out), "%s", (now / 500) % 2 ? "" : "SYNCING");
      progress = constrain(getScanProgress(), 0, 100);
      break;
    case HudStatus::Complete:
      snprintf(out, sizeof(out), "COMPLETE");
      break;
    case HudStatus::Idle:
      // H8.62: LIVE only while the phone is connected; SAVED is the last
      // detailed grid from storage.
      snprintf(out, sizeof(out), "%s", viewportDisplayActive() ? "CACHED"
                                       : !live3x3Data ? "AWAITING"
                                       : bleIsConnected() ? "LIVE" : "SAVED");
      break;
  }
}
void drawHudStatus(bool force) {
  if (!onGrid() || panelAsleep) return;
  char text[24];
  int progress;
  statusText(text, progress);
  if (!force && strcmp(text, renderedStatus) == 0 && progress == renderedProgress) return;
  if (force || strcmp(text, renderedStatus) != 0) {
    clearArea(kSideX, 32, kSideW, 10);
    const uint16_t color = hudStatus == HudStatus::Complete ? 0x4E4E
                         : hudStatus == HudStatus::Idle ? LABEL : CYAN_AP;
    textCentered(kSideX + kSideW / 2, 33, text, 1, color);
  }
  clearArea(kSideX + 2, 44, kSideW - 4, 4);
  if (progress >= 0) {  // twelve segments
    const int lit = progress * 12 / 100;
    for (int i = 0; i < 12; ++i)
      gfx->fillRect(kSideX + 2 + i * 6, 44, 5, 4, i < lit ? CYAN_AP : dimColor(CYAN_AP, 20));
  }
  snprintf(renderedStatus, sizeof(renderedStatus), "%s", text);
  renderedProgress = progress;
}

void drawSidePanel() {
  clearArea(kSideX - 2, 0, kWidth - kSideX + 2, kHeight);
  // Neon divider between the grid and the panel, brighter at both ends.
  gfx->drawFastVLine(kSideX - 2, 0, kHeight, dimColor(CYAN_AP, 30));
  gfx->drawFastVLine(kSideX - 2, 0, 14, CYAN_AP);
  gfx->drawFastVLine(kSideX - 2, kHeight - 14, 14, CYAN_AP);
  glitchCentered(kSideX + kSideW / 2, 3, "WDG//HUD", 1, WHITE);
  drawLinkState();
  drawHudStatus(true);
  drawSideClock();
  drawHeadingArrow();
  drawPaletteGuide();
  const bool on5x5 = activeNavigation && activeNavigation->screen == SCREEN_5X5;
  drawButton(kSideX, kSideButtonY[0], kSideW, kSideButtonH, on5x5 ? "3x3" : "5x5");
  drawButton(kSideX, kSideButtonY[1], kSideW, kSideButtonH, "OPER");
  drawButton(kSideX, kSideButtonY[2], kSideW, kSideButtonH, "SET");
}

// ---------------------------------------------------------------- screens
void draw3x3Screen() {
  clearArea(0, 0, kSideX - 2, kHeight);
  for (int slot = 0; slot < 9; ++slot) {
    if (viewportDisplayActive()) drawViewportTile(slot);
    else draw3x3Tile(slot);
    signature3x3[slot] = fingerprint3x3(slot);
  }
  signature3x3Ready = true;
  last3x3Live = live3x3Data;
  last3x3Viewport = viewportDisplayActive();
}

void draw5x5Screen() {
  clearArea(0, 0, kSideX - 2, kHeight);
  for (int slot = 0; slot < 25; ++slot) {
    draw5x5Tile(slot);
    signature5x5[slot] = fingerprint5x5(slot);
  }
  signature5x5Ready = true;
  last5x5Live = live3x3Data;
  last5x5Viewport = viewportDisplayActive();
}

// The phone's MY LOSSES panel, at the foot of Sector Intel (y top..239).
void drawLossPanel(const wdg::LossDetail& loss, uint16_t color, int top) {
  constexpr int x = 4, w = kWidth - 8;
  const int h = kHeight - 2 - top;
  neonPanel(x, top, w, h, 8, color, 16);
  hazardStripes(x + 3, top + 3, 7, h - 11, color);  // H8.46 warning stripes

  // Line 1: LOST // -61 AP, flips on the right.
  char line[64];
  snprintf(line, sizeof(line), "%s // -%ld AP", loss.lost ? "LOST" : "SKIRMISH",
           static_cast<long>(loss.apsLost));
  textAt(x + 16, top + 6, line, 2, color);
  snprintf(line, sizeof(line), "%ld FLIP%s", static_cast<long>(loss.flips), loss.flips == 1 ? "" : "S");
  textAt(x + w - 14 - textWidth(line, 1), top + 14, line, 1, LABEL);

  // Line 2: BY <attacker> in the attacker's gang color.
  int y = top + 27;
  if (loss.attacker[0]) {
    const uint16_t attackerColor =
        loss.attackerColor >= 0 ? static_cast<uint16_t>(loss.attackerColor) : WHITE;
    const uint8_t size = fitSize(loss.attacker, w - 48, 2);
    textAt(x + 16, y + (size == 2 ? 4 : 0), "BY", 1, LABEL);
    textAt(x + 34, y, loss.attacker, size, attackerColor);
    y += size * 8 + 4;
  }

  // Line 3: who holds it now, and when the last loss was.
  char age[16] = {}, when[24] = {};
  if (loss.ageSeconds >= 0) {
    lossAgeLabel(loss.ageSeconds, age, sizeof(age));
    snprintf(when, sizeof(when), "LAST %s", age);
  }
  if (loss.lost) {
    snprintf(line, sizeof(line), "HELD BY %s (%ld AP)", loss.owner, static_cast<long>(loss.ownerAps));
    const int room = w - 28 - (when[0] ? textWidth(when, 1) + 10 : 0);
    if (textWidth(line, 1) > room) line[max(0, room / 6)] = '\0';
    textAt(x + 16, y, line, 1, WHITE);
  } else {
    textAt(x + 16, y, "STILL OURS - UNDER ATTACK", 1, WHITE);
  }
  if (when[0]) textAt(x + w - 10 - textWidth(when, 1), y, when, 1, LABEL);
}

void drawDetailScreen() {
  drawPageHeader("SECTOR INTEL", false);  // H8.43: any tap returns to the grid
  // H8.41: the sector's WDGWars losses share the page with the tiers.
  int32_t lossNorth = 0, lossEast = 0;
  wdg::LossDetail loss;
  const bool hasLoss = inspectedSector(lossNorth, lossEast) && lossDetailAt(lossNorth, lossEast, loss);
  const uint8_t lossLevel = hasLoss ? lossLevelAt(lossNorth, lossEast) : 0;
  const uint16_t lossTint = lossLevel ? lossColor(lossLevel) : GREY;
  // Loss panel height: two lines plus the attacker line when there is one.
  const int lossTop = hasLoss ? (loss.attacker[0] ? 176 : 192) : kHeight;

  const bool from5x5 = activeNavigation && activeNavigation->detailFrom5x5;
  if (viewportDisplayActive() && !from5x5) {
    textCentered(kWidth / 2, hasLoss ? 80 : 100, "TIER DATA NOT LOADED", 2, YELLOW_AP);
    textCentered(kWidth / 2, hasLoss ? 108 : 130, "SYNC FOR FULL SECTOR DETAIL", 1, LABEL);
    if (hasLoss) drawLossPanel(loss, lossTint, lossTop);
    return;
  }
  const int index = activeNavigation ? activeNavigation->selectedSector : 4;
  static SectorData inspectSector;
  static int32_t inspectRaw[256];
  static int32_t inspectTiers[11];
  if (from5x5) {
    inspectSector = SectorData{};
    memset(inspectRaw, 0, sizeof(inspectRaw));
    memset(inspectTiers, 0, sizeof(inspectTiers));
    if (!geoCacheRead5x5(activeNavigation->selectedSector5x5, &inspectSector,
                         inspectRaw, inspectTiers)) {
      inspectSector.territoryColor = GREY;
      snprintf(inspectSector.gangName, sizeof(inspectSector.gangName), "UNKNOWN");
    }
  }
  const SectorData& sector = from5x5 ? inspectSector : sectors3x3[index];
  auto rawLevelAt = [&](int level) -> int32_t {
    return from5x5 ? inspectRaw[level] : liveRawLevels[index][level];
  };
  auto tierCountAt = [&](int tier) -> int32_t {
    return from5x5 ? inspectTiers[tier] : liveTierCounts[index][tier];
  };

  // Owner banner: gang name in its color on a dark tint of it.
  const char* gang = sector.gangName[0] ? sector.gangName : "UNKNOWN";
  const bool knownGang = sector.gangName[0] && strcmp(sector.gangName, "UNKNOWN") != 0 &&
                         strcmp(sector.gangName, "UNCLAIMED") != 0;
  const uint16_t gangColor = knownGang ? vivid(sector.territoryColor) : GREY;
  const wdg::GangNameLayout layout = wdg::layoutGangName(gang, 25, 51);
  char line1[97] = {}, line2[97] = {};
  memcpy(line1, gang, layout.line1Len);
  if (layout.twoLines()) memcpy(line2, gang + layout.line2Start, layout.line2Len);
  const int lineH = layout.textSize * 8 + 3;
  constexpr int bannerY = 38;
  const int bannerH = (line2[0] ? 2 : 1) * lineH + 9;
  neonPanel(4, bannerY, kWidth - 8, bannerH, 8, gangColor, 20);
  cornerFlag(4, bannerY, kWidth - 8, 8, gangColor);
  legend(14, bannerY, "OWNER", LABEL);
  textCentered(kWidth / 2, bannerY + 6, line1, layout.textSize, gangColor);
  if (line2[0]) textCentered(kWidth / 2, bannerY + 6 + lineH, line2, layout.textSize, gangColor);

  // TOTAL AP and the highest level present.
  const int statY = bannerY + bannerH + 6;
  char label[40];
  textAt(8, statY + 4, "TOTAL AP", 1, LABEL);
  snprintf(label, sizeof(label), "%d", sector.total);
  textAt(62, statY, label, 2, WHITE);
  int maxLevel = 0;
  for (int level = 1; level <= 255; ++level)
    if (rawLevelAt(level) > 0) maxLevel = level;
  const int maxTier = maxLevel ? min(10, (maxLevel - 1) / 10 + 1) : 0;
  snprintf(label, sizeof(label), "L%02d", maxLevel);
  const int maxX = kWidth - 8 - textWidth(label, 2);
  textAt(maxX - 30, statY + 4, "MAX", 1, LABEL);
  textAt(maxX, statY, label, 2, maxTier ? tierColor(maxTier) : LABEL);
  const int listTop = statY + 22;
  gfx->drawFastHLine(4, listTop - 3, kWidth - 8, RULE);
  for (int x = 4; x < kWidth - 4; x += 16) gfx->drawFastVLine(x, listTop - 5, 2, RULE);

  // All populated tiers in two columns of five: "T3 L21-30" left, the AP count
  // right-aligned. Rows shrink to fit above the loss panel.
  int tierList[10], tierCount = 0;
  for (int tier = 1; tier <= 10; ++tier)
    if (tierCountAt(tier) > 0) tierList[tierCount++] = tier;
  const int listBottom = lossTop - 4;
  if (!tierCount) {
    textCentered(kWidth / 2, (listTop + listBottom) / 2 - 8, "AWAITING DATA", 2, LABEL);
  } else {
    const int rows = min(5, tierCount > 5 ? 5 : tierCount);
    const int pitch = min(26, (listBottom - listTop) / max(rows, 1));
    const uint8_t countSize = pitch >= 18 ? 2 : 1;
    int32_t biggest = 1;
    for (int i = 0; i < tierCount; ++i) biggest = max(biggest, tierCountAt(tierList[i]));
    for (int i = 0; i < tierCount; ++i) {
      const int tier = tierList[i];
      const int col = i / 5, row = i % 5;
      const int x = col ? 170 : 8, y = listTop + row * pitch;
      char range[16], count[16];
      if (tier == 10 && maxLevel > 100) snprintf(range, sizeof(range), "T10 L91+");
      else snprintf(range, sizeof(range), "T%d L%d-%d", tier, (tier - 1) * 10 + 1, tier * 10);
      snprintf(count, sizeof(count), "%ld", static_cast<long>(tierCountAt(tier)));
      textAt(x, y + (countSize == 2 ? 4 : 0), range, 1, tierColor(tier));
      textAt(x + 140 - textWidth(count, countSize), y, count, countSize, tierColor(tier));
      // H8.46: a bar under each row, its share of the biggest tier.
      const int barY = y + (countSize == 2 ? 18 : 10);
      if (pitch >= 13 && barY + 2 < listBottom) {
        gfx->fillRect(x, barY, 140, 2, dimColor(tierColor(tier), 25));
        const int len = max(3, static_cast<int>(140LL * tierCountAt(tier) / biggest));
        gfx->fillRect(x, barY, len, 2, tierColor(tier));
      }
    }
    if (tierCount > 5) gfx->drawFastVLine(kWidth / 2, listTop - 1, rows * pitch - 2, RULE);
  }
  if (hasLoss) drawLossPanel(loss, lossTint, lossTop);
}

// H8.46: one stat in a chamfered cell, label top-left, value below, colored
// corner flag. Operator and Gang share the 2x2 grid of these.
// H8.56: a reply from the phone redraws OPERATOR or GANG only when something
// on the page changed. Each redraw clears the whole screen, so redrawing
// unchanged data on every reply made the page blink when it opened.
uint32_t fpMix(uint32_t h, const void* data, size_t count) {
  const uint8_t* bytes = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < count; ++i) { h ^= bytes[i]; h *= 16777619u; }
  return h;
}
template <typename T> uint32_t fpMix(uint32_t h, const T& value) { return fpMix(h, &value, sizeof(T)); }
uint32_t fpText(uint32_t h, const char* text) { return fpMix(h, text, strlen(text) + 1); }

uint32_t cardFingerprint() {
  const OperatorProfileData& p = operatorProfile;
  uint32_t h = 2166136261u;
  const uint8_t state = p.valid ? 0 : p.refreshing ? 1 : p.failed ? 2 : 3;
  h = fpMix(h, state);
  if (p.valid) {
    h = fpText(h, p.username); h = fpText(h, p.gang);
    h = fpMix(h, p.wifi); h = fpMix(h, p.ble); h = fpMix(h, p.total); h = fpMix(h, p.badges);
  }
  h = fpText(h, activityRank);
  const uint16_t gangColor = teamScreen.valid ? teamScreen.teamColor : CYAN_AP;
  return fpMix(h, gangColor);
}

uint32_t teamFingerprint() {
  const TeamScreenData& t = teamScreen;
  uint32_t h = 2166136261u;
  const uint8_t flags = (t.valid ? 1 : 0) | (t.noTeam ? 2 : 0) | (t.failed ? 4 : 0);
  h = fpMix(h, flags);
  h = fpText(h, t.name);
  h = fpMix(h, t.rank); h = fpMix(h, t.wifi); h = fpMix(h, t.ble);
  h = fpMix(h, t.total); h = fpMix(h, t.credits); h = fpMix(h, t.memberCount);
  return fpMix(h, t.teamColor);
}

uint32_t drawnCardFp = 0, drawnTeamFp = 0;
void drawCardScreen();
void drawTeamScreen();

void refreshCardScreen() {
  if (activeNavigation && activeNavigation->screen == SCREEN_CARD &&
      cardFingerprint() != drawnCardFp) drawCardScreen();
}
void refreshTeamScreen() {
  if (activeNavigation && activeNavigation->screen == SCREEN_TEAM &&
      teamFingerprint() != drawnTeamFp) drawTeamScreen();
}

void drawStatCell(int col, int row, const char* label, const char* value, uint16_t color) {
  constexpr int w = 154, h = 42;
  const int x = col ? kWidth - 4 - w : 4, y = 146 + row * 47;
  neonPanel(x, y, w, h, 8, dimColor(color, 70), 10);
  cornerFlag(x, y, w, 8, color);
  textAt(x + 10, y + 7, label, 1, LABEL);
  textAt(x + 10, y + 19, value, fitSize(value, w - 20, 2), color);
}

void drawCardScreen() {
  // H8.42: no buttons. The gang name opens GANG; any other tap goes to the grid.
  drawnCardFp = cardFingerprint();
  drawPageHeader("OPERATOR", false);
  uint8_t h = 0, m = 0;
  char clockText[6];
  if (readClock(h, m)) {
    snprintf(clockText, sizeof(clockText), "%02u:%02u", h, m);
    textAt(kWidth - 8 - textWidth(clockText, 2), 6, clockText, 2, CYAN_AP);
  }
  if (strcmp(activityRank, "--") != 0 && activityRank[0]) {  // magenta chip
    const int w = textWidth(activityRank, 1) + 14;
    chamferOutline(kWidth / 2 - w / 2, 37, w, 12, 4, ACCENT);
    textCentered(kWidth / 2, 39, activityRank, 1, ACCENT);
  }

  const char* callsign = operatorProfile.valid ? operatorProfile.username : "--";
  glitchCentered(kWidth / 2, 52, callsign, fitSize(callsign, kWidth - 16), WHITE);

  const char* gang = operatorProfile.valid ? operatorProfile.gang : "--";
  const wdg::GangNameLayout layout = wdg::layoutGangName(gang, 25, 51);
  char line1[97] = {}, line2[97] = {};
  memcpy(line1, gang, layout.line1Len);
  if (layout.twoLines()) memcpy(line2, gang + layout.line2Start, layout.line2Len);
  // The gang name is the way into GANG, so it sits in an outlined box.
  const int gangTextH = (line2[0] ? 2 : 1) * (layout.textSize * 8) + (line2[0] ? 3 : 0);
  // H8.45: in the gang's own color once GANG has loaded it.
  const uint16_t gangColor = teamScreen.valid ? vivid(teamScreen.teamColor) : CYAN_AP;
  neonPanel(4, kOperatorGangY, kWidth - 8, kOperatorGangH, 10, gangColor, 20);
  cornerFlag(4, kOperatorGangY, kWidth - 8, 10, gangColor);
  legend(14, kOperatorGangY, "GANG >>", LABEL);
  const int gangY = kOperatorGangY + (kOperatorGangH - gangTextH) / 2;
  textCentered(kWidth / 2, gangY, line1, layout.textSize, gangColor);
  if (line2[0]) textCentered(kWidth / 2, gangY + layout.textSize * 8 + 3, line2,
                             layout.textSize, gangColor);

  const char* state = operatorProfile.valid ? "WDGWARS // SYNCED"
                    : operatorProfile.refreshing ? "UPDATING PROFILE"
                    : operatorProfile.failed ? "UPDATE UNAVAILABLE" : "AWAITING PROFILE";
  char stateLine[40];
  snprintf(stateLine, sizeof(stateLine), "> %s", state);
  textCentered(kWidth / 2, 131, stateLine, 1,
               operatorProfile.failed && !operatorProfile.valid ? YELLOW_AP : LABEL);

  char wifi[20], ble[20], total[20], badges[20];
  if (operatorProfile.valid) {
    formatCount(operatorProfile.wifi, wifi);
    formatCount(operatorProfile.ble, ble);
    formatCount(operatorProfile.total, total);
    formatCount(operatorProfile.badges, badges);
  } else {
    strcpy(wifi, "--"); strcpy(ble, "--"); strcpy(total, "--"); strcpy(badges, "--");
  }
  drawStatCell(0, 0, "WI-FI", wifi, CYAN_AP);
  drawStatCell(1, 0, "BLE", ble, 0xFA36);
  drawStatCell(0, 1, "TOTAL", total, WHITE);
  drawStatCell(1, 1, "BADGES", badges, GREEN_OK);
}

constexpr uint16_t BLE_PINK = 0xFA36, GOLD = 0xFEA0;

void drawTeamScreen() {
  // H8.45: laid out like OPERATOR. Any tap returns to OPERATOR.
  drawnTeamFp = teamFingerprint();
  drawPageHeader("GANG", false);
  if (teamScreen.noTeam) { textCentered(kWidth / 2, 110, "NO GANG FOUND", 2, YELLOW_AP); return; }
  if (!teamScreen.valid) {
    textCentered(kWidth / 2, 110, teamScreen.failed ? "GANG UNAVAILABLE" : "NO CACHED GANG", 2, LABEL);
    return;
  }
  const uint16_t gangColor = vivid(teamScreen.teamColor);
  char rank[12];
  if (teamScreen.rank < 0) snprintf(rank, sizeof(rank), "--");
  else snprintf(rank, sizeof(rank), "#%ld", static_cast<long>(teamScreen.rank));
  textAt(kWidth - 8 - textWidth(rank, 2), 6, rank, 2, GOLD);

  // Gang name where OPERATOR has the callsign: large, in the gang's color.
  const wdg::GangNameLayout layout = wdg::layoutGangName(teamScreen.name, 25, 51);
  char line1[97] = {}, line2[97] = {};
  memcpy(line1, teamScreen.name, layout.line1Len);
  if (layout.twoLines()) memcpy(line2, teamScreen.name + layout.line2Start, layout.line2Len);
  const int lineH = layout.textSize * 8 + 3;
  const int nameH = (line2[0] ? 2 : 1) * lineH - 3;
  const int nameY = 40 + (38 - nameH) / 2;
  // H8.46: a dark offset shadow under the name, as a glow.
  const uint16_t shadow = dimColor(gangColor, 35);
  textCentered(kWidth / 2 + 2, nameY + 2, line1, layout.textSize, shadow);
  if (line2[0]) textCentered(kWidth / 2 + 2, nameY + lineH + 2, line2, layout.textSize, shadow);
  textCentered(kWidth / 2, nameY, line1, layout.textSize, gangColor);
  if (line2[0]) textCentered(kWidth / 2, nameY + lineH, line2, layout.textSize, gangColor);

  // Where OPERATOR has the gang box: rank and members in a box of the gang's color.
  neonPanel(4, kOperatorGangY, kWidth - 8, kOperatorGangH, 10, gangColor, 20);
  cornerFlag(4, kOperatorGangY, kWidth - 8, 10, gangColor);
  legend(14, kOperatorGangY, "ROSTER", LABEL);
  gfx->drawFastVLine(kWidth / 2, kOperatorGangY + 8, kOperatorGangH - 16, gangColor);
  char members[20];
  formatCount(static_cast<uint32_t>(teamScreen.memberCount), members);
  const int labelY = kOperatorGangY + 6, valueY = kOperatorGangY + 18;
  textCentered(80, labelY, "RANK", 1, LABEL);
  textCentered(80, valueY, rank, 2, GOLD);
  textCentered(240, labelY, teamScreen.memberCount == 1 ? "MEMBER" : "MEMBERS", 1, LABEL);
  textCentered(240, valueY, members, 2, WHITE);

  textCentered(kWidth / 2, 131, "> WDGWARS // GANG TOTALS", 1, LABEL);

  char wifi[20], ble[20], total[20], credits[20];
  auto put = [](int32_t v, char (&out)[20]) {
    if (v < 0) strcpy(out, "--"); else formatCount(static_cast<uint32_t>(v), out);
  };
  put(teamScreen.wifi, wifi); put(teamScreen.ble, ble);
  put(teamScreen.total, total); put(teamScreen.credits, credits);
  drawStatCell(0, 0, "WI-FI", wifi, CYAN_AP);
  drawStatCell(1, 0, "BLE", ble, BLE_PINK);
  drawStatCell(0, 1, "TOTAL", total, WHITE);
  drawStatCell(1, 1, "CREDITS", credits, GOLD);
}

void drawBrightnessChoices() {
  static const char* names[3] = {"LOW", "MED", "HIGH"};
  for (int i = 0; i < 3; ++i)
    drawButton(kChoiceX[i], kBrightnessRowY, kChoiceW, kChoiceH, names[i], brightnessLevel == i);
}
void drawStaleChoices() {
  static const char* names[3] = {"30M", "60M", "240M"};
  static const uint16_t values[3] = {30, 60, 240};
  for (int i = 0; i < 3; ++i)
    drawButton(kChoiceX[i], kStaleRowY, kChoiceW, kChoiceH, names[i],
               staleIntervalMinutes == values[i]);
}
void drawSettingsScreen() {
  drawPageHeader("SETTINGS");
  textAt(10, kBrightnessRowY - 20, "// BRIGHTNESS", 2, ACCENT);
  drawBrightnessChoices();
  textAt(10, kStaleRowY - 20, "// SECTOR SYNC", 2, ACCENT);
  drawStaleChoices();
  drawButton(kChoiceX[0], kCalibrateY, kChoiceX[2] + kChoiceW - kChoiceX[0], kCalibrateH,
             "CALIBRATE TOUCH");
}

void tickProfileTimeout() {
  if (operatorProfile.refreshing && millis() - operatorProfile.requestedAtMs > 40000UL) {
    operatorProfile.refreshing = false;
    operatorProfile.failed = true;
    if (!operatorProfile.valid && activeNavigation &&
        activeNavigation->screen == SCREEN_CARD) drawCardScreen();
  }
}
}  // namespace

// ==================================================================== Display.h

void initializeDisplay() {
  ledcAttach(kBacklight, 5000, 8);
  ledcWrite(kBacklight, 0);
  if (!gfx->begin()) {
    Serial.println("CYD display init FAILED");
    while (true) delay(1000);
  }
  gfx->fillScreen(BG);
  loadSettings();
  applyBrightness();
  loadGangSummary();
  #ifdef CYD_PANEL_ILI9341
  Serial.println("CYD display ready (ILI9341 320x240 landscape)");
#else
  Serial.println("CYD display ready (ST7789 320x240 landscape)");
#endif
}

void setDisplayAsleep(bool asleep) {
  panelAsleep = asleep;
  if (asleep) gfx->displayOff(); else gfx->displayOn();
  applyBrightness();
}

void showScreen(const Navigation& navigation) {
  // Only a real transition into OPERATOR or GANG asks the phone for fresh data.
  static ScreenMode previousScreen = SCREEN_3X3;
  const bool justOpenedTeam = navigation.screen == SCREEN_TEAM && previousScreen != SCREEN_TEAM;
  const bool justOpenedOperator = navigation.screen == SCREEN_CARD && previousScreen != SCREEN_CARD;
  previousScreen = navigation.screen;
  activeNavigation = &navigation;
  if (justOpenedTeam) { teamScreen.refreshing = true; requestTeamSummary(); }
  if (justOpenedOperator) {
    operatorProfile.refreshing = true;
    operatorProfile.failed = false;
    operatorProfile.requestedAtMs = millis();
    requestOperatorProfile();
  }
  switch (navigation.screen) {
    case SCREEN_3X3: draw3x3Screen(); drawSidePanel(); break;
    case SCREEN_5X5: draw5x5Screen(); drawSidePanel(); break;
    case SCREEN_DETAIL: drawDetailScreen(); break;
    case SCREEN_CARD: drawCardScreen(); break;
    case SCREEN_TEAM: drawTeamScreen(); break;
    case SCREEN_SETTINGS:
    case SCREEN_VISUALIZER_SETTINGS:  // no microphone on the CYD
      drawSettingsScreen();
      break;
  }
}

void refreshCachedGridTiles(const Navigation& navigation) {
  if (navigation.screen == SCREEN_3X3) {
    if (!signature3x3Ready || last3x3Live != live3x3Data ||
        last3x3Viewport != viewportDisplayActive()) { showScreen(navigation); return; }
    if (viewportDisplayActive()) return;
    for (int slot = 0; slot < 9; ++slot) {
      const uint64_t sig = fingerprint3x3(slot);
      if (sig == signature3x3[slot]) continue;
      draw3x3Tile(slot);
      signature3x3[slot] = sig;
    }
  } else if (navigation.screen == SCREEN_5X5) {
    if (!signature5x5Ready || last5x5Live != live3x3Data ||
        last5x5Viewport != viewportDisplayActive()) { showScreen(navigation); return; }
    if (viewportDisplayActive()) return;
    for (int slot = 0; slot < 25; ++slot) {
      const uint64_t sig = fingerprint5x5(slot);
      if (sig == signature5x5[slot]) continue;
      draw5x5Tile(slot);
      signature5x5[slot] = sig;
    }
  } else if (navigation.screen == SCREEN_DETAIL) {
    showScreen(navigation);
  }
}

void drawBlePairingCode(uint32_t code) {
  clearArea(0, 0, kWidth, kHeight);
  glitchCentered(kWidth / 2, 40, "BLE PAIRING", 3, WHITE);
  char digits[7];
  snprintf(digits, sizeof(digits), "%06lu", static_cast<unsigned long>(code));
  neonPanel(50, 84, kWidth - 100, 62, 12, CYAN_AP, 12);
  textCentered(kWidth / 2, 96, digits, 5, CYAN_AP);
  textCentered(kWidth / 2, 160, "ENTER ON YOUR PHONE", 2, WHITE);
  textCentered(kWidth / 2, 196, "Only pair when your phone asks", 1, LABEL);
}

void setOperatorProfile(const char* username, const char* gang, uint32_t wifi,
                        uint32_t ble, uint32_t total, uint32_t badges) {
  if (operatorProfile.valid && strcmp(operatorProfile.username, username) != 0) {
    snprintf(activityRank, sizeof(activityRank), "--");
    activityDays30 = -1;
  }
  snprintf(operatorProfile.username, sizeof(operatorProfile.username), "%s", username);
  snprintf(operatorProfile.gang, sizeof(operatorProfile.gang), "%s", gang);
  operatorProfile.wifi = wifi; operatorProfile.ble = ble;
  operatorProfile.total = total; operatorProfile.badges = badges;
  operatorProfile.valid = true; operatorProfile.refreshing = false; operatorProfile.failed = false;
  persistLastGoodOperator(operatorProfile.username, operatorProfile.gang, wifi, ble, total, badges);
  refreshCardScreen();
}

void operatorProfileFetchFailed() {
  operatorProfile.refreshing = false;
  operatorProfile.failed = true;
  refreshCardScreen();
}

void resetAccountPersonalDisplay() {
  operatorProfile = OperatorProfileData{};
  teamScreen = TeamScreenData{};
  lastSavedGang = SavedGangSummary{};
  haveSavedGang = false;
  snprintf(activityRank, sizeof(activityRank), "--");
  activityDays30 = -1;
  cydstore::forgetPersonal();  // H8.55: the old account's losses and activity
  refreshCardScreen();
  refreshTeamScreen();
}

void restoreScopedGangAfterProfile() {
  teamScreen = TeamScreenData{};
  loadGangSummary();
  refreshTeamScreen();
}

static void applyOperatorActivity(const char* rank, int days) {
  static const char* allowed[] = {"MACHINE", "RELENTLESS", "COMMITTED", "REGULAR", "CASUAL", "DORMANT"};
  const char* selected = "--";
  for (const auto* name : allowed) if (strcmp(name, rank) == 0) { selected = name; break; }
  snprintf(activityRank, sizeof(activityRank), "%s", selected);
  activityDays30 = days >= 0 && days <= 30 ? days : -1;
  refreshCardScreen();
}

void setOperatorActivity(const char* rank, int days) {
  applyOperatorActivity(rank, days);
  if (operatorProfile.valid)
    cydstore::saveActivity(operatorProfile.username, activityRank, activityDays30);
}

// H8.55: from the microSD card at boot; not written back.
void restoreOperatorActivity(const char* rank, int days) { applyOperatorActivity(rank, days); }

const char* currentOperatorUsername() {
  return operatorProfile.valid ? operatorProfile.username : "";
}

void setTeamSummary(const char* name, int32_t rank, uint32_t memberCount, int32_t wifi,
                    int32_t ble, int32_t total, int32_t credits, uint16_t teamColor) {
  snprintf(teamScreen.name, sizeof(teamScreen.name), "%s", name);
  teamScreen.rank = rank; teamScreen.memberCount = memberCount;
  teamScreen.wifi = wifi; teamScreen.ble = ble; teamScreen.total = total;
  teamScreen.credits = credits; teamScreen.teamColor = teamColor;
  teamScreen.valid = true; teamScreen.noTeam = false; teamScreen.failed = false;
  teamScreen.refreshing = false;
  saveGangSummary();
  refreshTeamScreen();
}
void setTeamNoTeam() {
  teamScreen = TeamScreenData{};
  teamScreen.noTeam = true;
  saveGangSummary(true);
  refreshTeamScreen();
}
void setTeamFetchFailed() {
  teamScreen.refreshing = false;
  teamScreen.failed = true;
  refreshTeamScreen();
}
bool teamDataAvailable() { return teamScreen.valid; }

// ---------------------------------------------------------------- status ticker
bool isHudInitializing() { return hudStatus == HudStatus::Initializing; }
bool isHudAnnouncementActive() { return hudStatus != HudStatus::Idle; }

static void setStatus(HudStatus next) {
  hudStatus = next;
  statusStarted = millis();
  drawHudStatus(true);
}
void startHudTicker(const char*) { setStatus(HudStatus::Fetching); }
void startHudSynchronizing() { setStatus(HudStatus::Synchronizing); }
void startHudChecking() {
  if (hudStatus == HudStatus::Fetching || hudStatus == HudStatus::Synchronizing) return;
  setStatus(HudStatus::Checking);
}
void stopHudChecking() { if (hudStatus == HudStatus::Checking) stopHudTicker(true); }
void startHudCompletion() { setStatus(HudStatus::Complete); }
void stopHudTicker(bool) { setStatus(HudStatus::Idle); }

void tickHudTicker() {
  const uint32_t now = millis();
  if (hudStatus == HudStatus::Checking && now - statusStarted >= 8000UL) { stopHudChecking(); return; }
  if (hudStatus == HudStatus::Complete && now - statusStarted >= 1500UL) { stopHudTicker(false); return; }
  static uint32_t lastFrame = 0;
  if (now - lastFrame < 100UL) return;
  lastFrame = now;
  drawHudStatus(false);  // repaints only when the text or progress changed
}

void tickConnectionIcons() {
  static uint32_t lastCheck = 0;
  if (millis() - lastCheck < 1000UL) return;
  lastCheck = millis();
  if (onGrid()) {
    drawLinkState();
    drawSideClock();
  } else if (activeNavigation && (activeNavigation->screen == SCREEN_CARD ||
                                  activeNavigation->screen == SCREEN_TEAM)) {
    tickProfileTimeout();
  }
}

bool syncOperatorClock(uint16_t year, uint8_t month, uint8_t day, uint8_t hours,
                       uint8_t minutes, uint8_t seconds, uint8_t weekday) {
  const bool leap = (year % 4 == 0) && ((year % 100 != 0) || (year % 400 == 0));
  static constexpr uint8_t daysPerMonth[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (year < 2020 || year > 2099 || month < 1 || month > 12 || day < 1 ||
      day > daysPerMonth[month - 1] + (month == 2 && leap) || hours > 23 ||
      minutes > 59 || seconds > 59 || weekday > 6)
    return false;
  clockSecondsOfDay = hours * 3600UL + minutes * 60UL + seconds;
  clockAnchorMs = millis();
  clockValid = true;
  cydstore::noteClock(year, month, day, hours, minutes, seconds);
  return true;
}

void tickLiveHeading() {
  const uint32_t now = millis();
  if (now - lastHeadingCheckMs < 250UL) return;
  lastHeadingCheckMs = now;
  float bearing = 0.0f, speedMph = 0.0f;
  uint32_t serial = 0;
  if (!getGpsHeadingUpdate(bearing, speedMph, serial) || gpsFixAgeMs() > 3000UL ||
      serial == consumedBearingSerial) return;
  consumedBearingSerial = serial;
  if (speedMph < 5.0f) return;  // stationary GPS noise never turns the arrow
  const int octant = static_cast<int>(floorf((bearing + 22.5f) / 45.0f)) % 8;
  if (octant == displayedHeading) return;
  displayedHeading = octant;
  if (onGrid()) drawHeadingArrow();
}

void cyd::drawTouchCalibrationTarget(int x, int y, int step, int total) {
  clearArea(0, 0, kWidth, kHeight);
  glitchCentered(kWidth / 2, 80, "TOUCH CALIBRATION", 2, WHITE);
  char line[32];
  snprintf(line, sizeof(line), "PRESS AND HOLD THE + (%d/%d)", step, total);
  textCentered(kWidth / 2, 110, line, 1, WHITE);
  textCentered(kWidth / 2, 126, "a stylus or fingernail is most accurate", 1, LABEL);
  gfx->drawFastHLine(x - 12, y, 25, YELLOW_AP);
  gfx->drawFastVLine(x, y - 12, 25, YELLOW_AP);
  gfx->drawCircle(x, y, 6, YELLOW_AP);
}

int sectorIndexForGridPosition(int slot) { return slot >= 0 && slot < 9 ? slot : 4; }

void setSettingsBrightnessLevel(uint8_t level) {
  if (level >= 3 || brightnessLevel == level) return;
  brightnessLevel = level;
  applyBrightness();
  Preferences prefs;
  if (prefs.begin("wdghud", false)) {
    prefs.putUChar("brightnessRaw", kBrightnessSteps[level]);
    prefs.end();
  }
  if (activeNavigation && activeNavigation->screen == SCREEN_SETTINGS) drawBrightnessChoices();
}

uint16_t getStaleIntervalMinutes() { return staleIntervalMinutes; }
void selectStaleIntervalMinutes(uint16_t minutes) {
  if ((minutes != 30 && minutes != 60 && minutes != 240) || minutes == staleIntervalMinutes) return;
  staleIntervalMinutes = minutes;
  Preferences prefs;
  if (prefs.begin("wdghud", false)) {
    prefs.putUShort("staleMinutes", staleIntervalMinutes);
    prefs.end();
  }
  notifyStaleIntervalChanged(staleIntervalMinutes);
  if (activeNavigation && activeNavigation->screen == SCREEN_SETTINGS) drawStaleChoices();
}

// No microphone on the CYD: the visualizer settings are fixed off.
bool isVisualizerEnabled() { return false; }
bool isVisualizerRainbowMode() { return false; }
void toggleVisualizerEnabled() {}
void toggleVisualizerColorMode() {}
void selectVisualizerPaletteColor(uint8_t) {}

// IdleAudio.h stubs (IdleAudio.cpp drives the watch's ES7210 microphone).
void initializeIdleAudio() {}
void setIdleAudioActive(bool) {}
bool getIdleAudioLevels(uint8_t (&)[20]) { return false; }
IdleAudioState getIdleAudioState() { return IdleAudioState::Unavailable; }
