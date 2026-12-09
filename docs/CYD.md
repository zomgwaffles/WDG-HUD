# CYD — the Cheap Yellow Display HUD

WDG // HUD also runs on the **ESP32-2432S028R "Cheap Yellow Display" (CYD)**, 2-USB revision: an ESP32 with a 320×240 landscape panel and an XPT2046 resistive touch screen. It shares the watch's firmware project and Bluetooth protocol, sector cache and saved-data format. Only the screen and touch code differ, under `WDGHeadsUp/src/cyd/`.

Friends installing from a kit: follow [FRIEND_INSTALL.md](FRIEND_INSTALL.md). This page is the developer and reference view.

## Build and flash

| Environment | Panel | Notes |
| --- | --- | --- |
| `cyd` | ILI9341 | Default; most 2-USB CYDs |
| `cyd-st7789` | ST7789 | Use if `cyd` leaves the screen plain white |

```powershell
cd .\WDGHeadsUp
pio run -e cyd
pio run -e cyd -t upload --upload-port COMxx
```

The CYD's USB serial chip is a **CH340**. Windows often gives it a **new COM number** after a replug, so check it before every upload:

```powershell
Get-PnpDevice -PresentOnly | Where-Object FriendlyName -match 'CH340' | Select-Object -ExpandProperty FriendlyName
```

**Opening the serial port resets the CYD.** That includes a serial monitor or a log script. Loss markers live in RAM only, so they disappear until the phone sends them again.

## Differences from the watch

| | Watch | CYD |
| --- | --- | --- |
| Bluetooth name | `WDG HUD` | `WDG HUD CYD`; pick **CYD** under **HUD DEVICE** in the app |
| Navigation | Swipes and taps | Taps and buttons; resistive panels are poor at swipes |
| Clock | Real-time clock | Set from the phone's `TIME` message, lost on reboot until the phone sends it again |
| Battery gauge, microphone visualizer | Yes | No |
| Loss / skirmish markers | Not yet (the firmware answers `LOSS?` with `ERR:UNKNOWN_COMMAND`) | Yes |
| Touch calibration | Not needed | 4-point, on first boot and from **SET → CALIBRATE TOUCH**; saved in NVS (`touchCal`) |

The **BOOT** button (GPIO0) behaves as on the watch: a short press while disconnected restarts Bluetooth advertising.

## Screens and controls

The grid fills the left 240×240. A 76-pixel column on the right shows:
- the WDG//HUD title;
- GPS and BLE link lights, the sync status and progress bar;
- the clock and the heading arrow;
- a tier colour key;
- the **5x5/3x3**, **OPER** and **SET** buttons.

| Screen | Open | Leave |
| --- | --- | --- |
| **3×3** | Default | **5x5** button |
| **5×5** | **5x5** button | **3x3** button |
| **SECTOR INTEL** | Tap a grid square | Any tap returns to the grid it came from |
| **OPERATOR** | **OPER** | Tap the boxed gang name for GANG; any other tap returns to the grid |
| **GANG** | Gang name on OPERATOR | Any tap returns to OPERATOR |
| **SETTINGS** | **SET** | **BACK** |

The grid squares:
- **3×3 square:**
  - AP total;
  - up to three tier lines (`T2:350`);
  - the hardest tier present, filling the cut top-right corner;
  - a border in the owning gang's colour.
- **5×5 square:** AP total, plus the hardest-tier corner.
- **Unknown square:** dim yellow hatching with `?`.
- **5×5 centre square:** a magenta bar at its foot.

**Loss markers** are a down-pointing triangle in the top-left corner of a square. The colour is set by the APs lost:

| Colour | APs lost |
| --- | --- |
| Grey | 25 or more |
| Yellow | 50 or more |
| Orange | 100 or more |
| Red | 500 or more |

These are the same bands as the phone's HUD view. SECTOR INTEL shows the sector's tiers and, when present, a striped loss panel at the bottom:
- **LOST** or **SKIRMISH**, and the APs lost;
- the number of flips;
- the attacker, in their gang colour;
- the current holder;
- how long ago the last loss was.

**SETTINGS:**
- **BRIGHTNESS:** LOW / MED / HIGH.
- **SECTOR SYNC:** 30M / 60M / 240M, the same AP-detail freshness setting as the watch, sent to the phone as `CFG:STALE,N`.
- **CALIBRATE TOUCH.**

Both brightness and sector sync are saved in NVS under the same keys as on the watch.

## Theme

The CYD is drawn in a neon "cyberpunk" style:
- faint CRT scanlines;
- chamfered frames with a glow;
- a slanted page-title tab;
- magenta accents.

The AP tier colours are exactly the watch's. Gang colours are drawn brighter (`vivid()` in `CydDisplay.cpp`). The panel's own refresh is about 73–79 Hz, set by the graphics library. The firmware repaints only what changed.

## Loss data on the wire

The phone fetches `/api/my-losses` (the website login session) for the 5×5 around you, at most every 5 minutes. It forwards losses only to a HUD that answers `LOSS?` with `LOSS,1`:

```text
LOSS,<north>,<east>,<25 digits 0-4>                      -> LOSS:OK | LOSS:INVALID
LOSSD,<n>,<e>,<L|S>,<apsLost>,<flips>,<ownerAps>,<color565|->,<ageSec|->,<owner>,<attacker>
                                                         -> LOSSD:OK | LOSSD:FULL | LOSSD:INVALID
```

In the `LOSS` message, the 25 digits are the 5×5 levels, north row first and west to east. A new window clears the stored details. The data is kept in RAM only, and the phone resends all of it after every new Bluetooth connection.
