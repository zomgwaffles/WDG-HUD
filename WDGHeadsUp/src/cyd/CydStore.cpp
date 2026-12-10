// H8.55: optional microSD storage for the CYD. See CydStore.h.
#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <SPI.h>
#include "sd_diskio.h"

// FATFS disk init (fatfs/src/diskio.h; DSTATUS is a BYTE, 0x01 = STA_NOINIT).
extern "C" uint8_t ff_disk_initialize(uint8_t pdrv);
#include <cstring>
#include "CydStore.h"
#include "BleTransport.h"
#include "LossWindow.h"

// CydDisplay.cpp: the Operator callsign on screen, "" when none.
const char* currentOperatorUsername();
void restoreOperatorActivity(const char* rank, int days);

namespace cydstore {
namespace {

constexpr int8_t kSdSck = 18, kSdMiso = 19, kSdMosi = 23, kSdCs = 5;
// Tried in order: some cards or long CYD traces only manage slower clocks.
constexpr uint32_t kSdHz[] = {10000000, 4000000, 1000000};
constexpr uint32_t kRemountMs = 60000;
constexpr uint32_t kLossSaveDelayMs = 2000;
constexpr char kRoot[] = "/wdghud";
constexpr char kSectorRoot[] = "/wdghud/s";
constexpr char kLossPath[] = "/wdghud/losses.bin";
constexpr char kActivityPath[] = "/wdghud/activity.bin";

SPIClass sdSpi(VSPI);
bool mounted = false;
bool everMounted = false;
uint32_t lastMountTryMs = 0;
char mountNote[96] = "";

uint32_t fnv(const uint8_t* data, size_t count) {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < count; ++i) { h ^= data[i]; h *= 16777619u; }
  return h;
}

bool mount() {
  lastMountTryMs = millis();
  SD.end();
  sdSpi.end();
  sdSpi.begin(kSdSck, kSdMiso, kSdMosi, kSdCs);
  bool ok = false;
  bool answered = false;
  for (uint32_t hz : kSdHz) {
    // Probe the card first so a failure says whether the card answered at
    // all or answered but holds a filesystem we cannot read (e.g. exFAT).
    // sdcard_init() only registers the drive; ff_disk_initialize() is what
    // actually talks to the card (H8.61: H8.56 skipped it, so every probe
    // read CARD_NONE and SD.begin() was never tried).
    const uint8_t probe = sdcard_init(kSdCs, &sdSpi, hz);
    if (probe == 0xFF) continue;
    const uint8_t status = ff_disk_initialize(probe);
    const sdcard_type_t type = sdcard_type(probe);
    const uint64_t mb = static_cast<uint64_t>(sdcard_num_sectors(probe)) *
                        sdcard_sector_size(probe) / (1024ULL * 1024ULL);
    sdcard_uninit(probe);
    if ((status & 0x01) || type == CARD_NONE || type == CARD_UNKNOWN) continue;  // STA_NOINIT
    answered = true;
    snprintf(mountNote, sizeof(mountNote), "card type %d, %llu MB, at %lu kHz",
             static_cast<int>(type), static_cast<unsigned long long>(mb),
             static_cast<unsigned long>(hz / 1000));
    if (SD.begin(kSdCs, sdSpi, hz, "/sd", 4, false) && SD.cardType() != CARD_NONE) {
      ok = true;
      break;
    }
    SD.end();
  }
  if (!ok) {
    if (!answered) {
      snprintf(mountNote, sizeof(mountNote), "card did not answer at any speed (seated? CS 5)");
    } else {
      const size_t used = strlen(mountNote);
      snprintf(mountNote + used, sizeof(mountNote) - used, ": filesystem not FAT32?");
    }
    mounted = false;
    return false;
  }
  if (!SD.exists(kRoot)) SD.mkdir(kRoot);
  if (!SD.exists(kSectorRoot)) SD.mkdir(kSectorRoot);
  mounted = SD.exists(kSectorRoot);
  if (mounted) everMounted = true;
  return mounted;
}

void lost(const char* what, const char* path) {
  Serial.printf("H8.55 SD %s failed: %s (card unmounted, retry in 60 s)\n", what, path);
  SD.end();
  mounted = false;
}

// Creates the parent folder of a sector file (/wdghud/s/<north>).
bool ensureParent(const char* path) {
  const char* slash = strrchr(path, '/');
  if (!slash || slash == path) return true;
  char dir[48];
  const size_t n = static_cast<size_t>(slash - path);
  if (n >= sizeof(dir)) return false;
  memcpy(dir, path, n);
  dir[n] = 0;
  return SD.exists(dir) || SD.mkdir(dir);
}

// ---------------------------------------------------------------- clock
bool clockKnown = false;
int64_t clockWallAtAnchor = 0;
uint32_t clockAnchorMs = 0;

int64_t daysSince2020(uint16_t year, uint8_t month, uint8_t day) {
  static const uint16_t before[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
  int64_t days = 0;
  for (uint16_t y = 2020; y < year; ++y)
    days += (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) ? 366 : 365;
  const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
  days += before[month - 1] + (leap && month > 2 ? 1 : 0) + (day - 1);
  return days;
}

// ---------------------------------------------------------------- personal
struct SavedActivity {
  uint32_t magic = 0x31434157UL;  // 'WAC1'
  uint16_t version = 1;
  uint16_t bytes = sizeof(SavedActivity);
  char username[21] = {};
  char rank[16] = {};
  int32_t days = -1;
  uint32_t checksum = 0;
};

struct SavedLosses {
  uint32_t magic = 0x31534C57UL;  // 'WLS1'
  uint16_t version = 1;
  uint16_t bytes = sizeof(SavedLosses);
  char username[21] = {};
  wdg::LossWindow window;
  wdg::LossDetail entry[wdg::kLossWindowCells];
  int64_t wall[wdg::kLossWindowCells] = {};
  uint32_t checksum = 0;
};

template <typename T>
uint32_t checksumOf(const T& v) {
  return fnv(reinterpret_cast<const uint8_t*>(&v), offsetof(T, checksum));
}

// Static scratch: ~2.6 KB each, kept off the loop task's stack.
SavedLosses lossScratch;
wdg::LossWindow windowScratch;
wdg::LossDetailTable tableScratch;

uint32_t savedLossGen = 0, seenLossGen = 0, lossChangedAt = 0;
bool lossBaselineSet = false;

void saveLosses() {
  copyLossState(windowScratch, tableScratch);
  bool any = windowScratch.valid;
  for (const auto& e : tableScratch.entry) any = any || e.valid;
  if (!any) {
    removeFile(kLossPath);
    return;
  }
  const char* user = currentOperatorUsername();
  if (!user || !user[0]) return;  // no callsign yet: nothing to scope it to
  lossScratch = SavedLosses{};
  snprintf(lossScratch.username, sizeof(lossScratch.username), "%s", user);
  lossScratch.window = windowScratch;
  int64_t now = 0;
  wallSeconds(now);
  const uint32_t nowMs = millis();
  for (int i = 0; i < wdg::kLossWindowCells; ++i) {
    lossScratch.entry[i] = tableScratch.entry[i];
    lossScratch.wall[i] = tableScratch.wallOf(i, nowMs, now);
  }
  lossScratch.checksum = checksumOf(lossScratch);
  if (writeFile(kLossPath, reinterpret_cast<const uint8_t*>(&lossScratch), sizeof(lossScratch)))
    Serial.printf("H8.55 SD saved losses (window=%d)\n", windowScratch.valid ? 1 : 0);
}

void restoreLosses(const char* username) {
  std::vector<uint8_t> bytes;
  if (!readFile(kLossPath, bytes, sizeof(SavedLosses)) || bytes.size() != sizeof(SavedLosses))
    return;
  memcpy(&lossScratch, bytes.data(), sizeof(lossScratch));
  const SavedLosses blank;
  if (lossScratch.magic != blank.magic || lossScratch.version != blank.version ||
      lossScratch.bytes != blank.bytes || lossScratch.checksum != checksumOf(lossScratch) ||
      lossScratch.username[sizeof(lossScratch.username) - 1] != 0 ||
      strcmp(lossScratch.username, username) != 0) {
    Serial.println("H8.55 SD losses not restored (other callsign or damaged)");
    return;
  }
  tableScratch.clear();
  const uint32_t nowMs = millis();
  int restored = 0;
  for (int i = 0; i < wdg::kLossWindowCells; ++i) {
    if (!lossScratch.entry[i].valid) continue;
    wdg::LossDetail d = lossScratch.entry[i];
    d.ageSeconds = -1;  // age comes back from the wall clock, if known
    if (tableScratch.put(d, nowMs, lossScratch.wall[i])) ++restored;
  }
  restoreLossState(lossScratch.window, tableScratch);
  savedLossGen = seenLossGen = lossGeneration();
  Serial.printf("H8.55 SD restored losses (window=%d details=%d)\n",
                lossScratch.window.valid ? 1 : 0, restored);
}

void restoreActivity(const char* username) {
  std::vector<uint8_t> bytes;
  if (!readFile(kActivityPath, bytes, sizeof(SavedActivity)) ||
      bytes.size() != sizeof(SavedActivity))
    return;
  SavedActivity a;
  memcpy(&a, bytes.data(), sizeof(a));
  const SavedActivity blank;
  if (a.magic != blank.magic || a.version != blank.version || a.bytes != blank.bytes ||
      a.checksum != checksumOf(a) || a.username[sizeof(a.username) - 1] != 0 ||
      a.rank[sizeof(a.rank) - 1] != 0 || strcmp(a.username, username) != 0)
    return;
  restoreOperatorActivity(a.rank, a.days);
  Serial.printf("H8.55 SD restored activity %s\n", a.rank);
}

}  // namespace

bool begin() {
  const bool ok = mount();
  if (ok) {
    Serial.printf("H8.55 SD card mounted (%s)\n", mountNote);
  } else {
    Serial.printf("H8.55 no SD card: built-in storage only (%s)\n", mountNote);
  }
  return ok;
}

bool available() { return mounted; }

bool writeFile(const char* path, const uint8_t* data, size_t length) {
  if (!mounted) return false;
  if (!ensureParent(path)) { lost("mkdir", path); return false; }
  char tmp[64];
  if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= static_cast<int>(sizeof(tmp))) return false;
  File f = SD.open(tmp, FILE_WRITE);
  if (!f) { lost("open", tmp); return false; }
  const size_t wrote = f.write(data, length);
  f.flush();
  f.close();
  if (wrote != length) { lost("write", tmp); return false; }
  // FAT cannot rename over an existing file. A cut between these two steps
  // leaves only the .tmp copy, which readFile() also accepts.
  if (SD.exists(path)) SD.remove(path);
  if (!SD.rename(tmp, path)) { lost("rename", path); return false; }
  return true;
}

bool readFile(const char* path, std::vector<uint8_t>& out, size_t maxBytes) {
  out.clear();
  if (!mounted) return false;
  char tmp[64];
  snprintf(tmp, sizeof(tmp), "%s.tmp", path);
  for (const char* candidate : {path, static_cast<const char*>(tmp)}) {
    if (!SD.exists(candidate)) continue;
    File f = SD.open(candidate, FILE_READ);
    if (!f) continue;
    const size_t size = f.size();
    if (size == 0 || size > maxBytes) { f.close(); continue; }
    out.resize(size);
    const size_t got = f.read(out.data(), size);
    f.close();
    if (got == size) return true;
    out.clear();
  }
  return false;
}

bool removeFile(const char* path) {
  if (!mounted) return false;
  char tmp[64];
  snprintf(tmp, sizeof(tmp), "%s.tmp", path);
  if (SD.exists(tmp)) SD.remove(tmp);
  return !SD.exists(path) || SD.remove(path);
}

void sectorPath(int32_t north, int32_t east, char* out, size_t size) {
  snprintf(out, size, "%s/%ld/%ld.bin", kSectorRoot, static_cast<long>(north),
           static_cast<long>(east));
}

void noteClock(uint16_t year, uint8_t month, uint8_t day,
               uint8_t hours, uint8_t minutes, uint8_t seconds) {
  if (year < 2020 || month < 1 || month > 12 || day < 1 || day > 31) return;
  clockWallAtAnchor = daysSince2020(year, month, day) * 86400LL +
                      hours * 3600LL + minutes * 60LL + seconds;
  clockAnchorMs = millis();
  clockKnown = true;
}

bool wallSeconds(int64_t& out) {
  if (!clockKnown) return false;
  out = clockWallAtAnchor + static_cast<int64_t>((millis() - clockAnchorMs) / 1000UL);
  return true;
}

void saveActivity(const char* username, const char* rank, int days) {
  if (!mounted || !username || !username[0] || !rank) return;
  SavedActivity a;
  snprintf(a.username, sizeof(a.username), "%s", username);
  snprintf(a.rank, sizeof(a.rank), "%s", rank);
  a.days = days;
  a.checksum = checksumOf(a);
  writeFile(kActivityPath, reinterpret_cast<const uint8_t*>(&a), sizeof(a));
}

void restorePersonal(const char* username) {
  savedLossGen = seenLossGen = lossGeneration();
  lossBaselineSet = true;
  if (!mounted || !username || !username[0]) return;
  restoreActivity(username);
  restoreLosses(username);
}

void forgetPersonal() {
  clearLossState();
  removeFile(kLossPath);
  removeFile(kActivityPath);
  savedLossGen = seenLossGen = lossGeneration();
  Serial.println("H8.55 SD personal data cleared (account changed)");
}

void tick() {
  const uint32_t now = millis();
  if (!mounted) {
    // Only retry a card that worked once: an empty slot stays quiet.
    if (everMounted && now - lastMountTryMs > kRemountMs && mount())
      Serial.println("H8.55 SD card remounted");
    return;
  }
  if (!lossBaselineSet) return;
  const uint32_t gen = lossGeneration();
  if (gen != seenLossGen) { seenLossGen = gen; lossChangedAt = now; }
  if (seenLossGen != savedLossGen && now - lossChangedAt > kLossSaveDelayMs) {
    savedLossGen = seenLossGen;
    saveLosses();
  }
}

}  // namespace cydstore
