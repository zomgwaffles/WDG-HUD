#pragma once
// H8.55: optional microSD storage on the CYD (VSPI: SCK 18, MISO 19, MOSI 23,
// CS 5). Everything here is a best-effort extra on top of the built-in NVS
// storage: with no card, or a bad one, the HUD behaves exactly as before.
//
// Layout on the card (FAT32):
//   /wdghud/geo.bin             the 25-sector working cache (same blob as NVS)
//   /wdghud/grid.bin            the last complete 3x3 (same blob as NVS)
//   /wdghud/s/<north>/<east>.bin one file per sector ever received
//   /wdghud/losses.bin          the loss window and its details
//   /wdghud/activity.bin        the Operator activity chip
//
// Every file is written to <name>.tmp first and then renamed over the old
// one, so a power cut mid-write leaves the old or the new copy, never half.
// Main loop only: none of this is safe from the NimBLE callback thread.
#include <stddef.h>
#include <stdint.h>
#include <vector>

namespace cydstore {

// Mounts the card; false (and the HUD carries on without it) when absent.
bool begin();
bool available();

bool writeFile(const char* path, const uint8_t* data, size_t length);
bool readFile(const char* path, std::vector<uint8_t>& out, size_t maxBytes);
bool removeFile(const char* path);

// One sector's record file under /wdghud/s/.
void sectorPath(int32_t north, int32_t east, char* out, size_t size);

// Local wall-clock seconds (from the phone's TIME), for loss ages across
// reboots. False until the HUD has been told the time since boot.
void noteClock(uint16_t year, uint8_t month, uint8_t day,
               uint8_t hours, uint8_t minutes, uint8_t seconds);
bool wallSeconds(int64_t& out);

// Operator activity chip and the loss markers, scoped to the callsign they
// belong to. restorePersonal() runs after the Operator profile is restored.
void saveActivity(const char* username, const char* rank, int days);
void restorePersonal(const char* username);
void forgetPersonal();

// Debounced loss saves and card remount retries.
void tick();

}  // namespace cydstore
