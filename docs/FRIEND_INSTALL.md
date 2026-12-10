# WDG // HUD — install guide for friends

This kit is a **private test build** of WDG // HUD, a heads-up display for [WDGWars](https://wdgwars.pl/). It is not a public release, so please don't repost the files. You need:

- an **Android phone** with Bluetooth and GPS (Android 8 or newer);
- one HUD: either the **Waveshare ESP32-S3 Touch AMOLED 2.06" watch** or a **"Cheap Yellow Display" (CYD)**, ESP32-2432S028R;
- a **WDGWars account** and its API key;
- a computer with **Chrome or Edge** and a USB **data** cable (a charge-only cable won't work), for the one-time firmware flash.

The phone does the work: it uses GPS, talks to WDGWars and sends the results to the HUD over Bluetooth. The HUD can't fetch anything by itself. It keeps showing the last data it received when the phone or the internet drops out.

## What's in the kit

| File | What it is |
| --- | --- |
| `WDGHUD-1.0.0-rcNN.apk` | The Android app |
| `firmware/wdghud-watch-FULL-flash-at-0x0.bin` | Watch firmware, first install |
| `firmware/wdghud-cyd-ili9341-FULL-flash-at-0x0.bin` | CYD firmware, first install (most CYDs) |
| `firmware/wdghud-cyd-st7789-FULL-flash-at-0x0.bin` | CYD firmware for boards with an ST7789 panel |
| `firmware/*-UPDATE-flash-at-0x10000.bin` | Same firmware, for updating later without losing saved data |
| `SHA256SUMS.txt`, `BUILD_INFO.txt` | Checksums, and the exact source version |
| `LICENSE.txt`, `THIRD_PARTY_NOTICES.md` | Licences (GPL-3.0-only; source link in `BUILD_INFO.txt`) |

Optional check that the download isn't damaged, in PowerShell inside the kit folder:

```powershell
Get-FileHash .\WDGHUD-*.apk -Algorithm SHA256
```

The result should match the line for the APK in `SHA256SUMS.txt`.

## 1. Flash the HUD (once)

1. Plug the HUD into the computer with the data cable.
   - **CYD:** if Windows doesn't show a new COM port, install the **CH340** USB driver.
2. Open **https://espressif.github.io/esptool-js/** in Chrome or Edge.
3. Click **Connect** and pick the HUD's port. The CYD shows as *USB-SERIAL CH340*; the watch shows as a *USB JTAG/serial* device.
4. Under **Flash Address** enter `0x0`, and choose the **FULL** file for your board:
   - watch: `wdghud-watch-FULL-flash-at-0x0.bin`
   - CYD: `wdghud-cyd-ili9341-FULL-flash-at-0x0.bin`
5. Click **Program** and wait for it to finish (about a minute), then unplug and replug the HUD.

**CYD only:**
- **Screen stays plain white:** your board has the other panel type. Flash `wdghud-cyd-st7789-FULL-flash-at-0x0.bin` the same way.
- **First boot:** the CYD asks you to calibrate touch. Press and hold each **+** in turn (4 of them); a stylus or fingernail works best. It's saved, and you can redo it later from **SET → CALIBRATE TOUCH**.

## 2. Install the app

1. Copy the `.apk` to the phone, or download it there, and open it.
2. If Android asks, allow your file manager or browser to **install unknown apps**.
3. Install, then open **WDG // HUD**. Allow **Bluetooth**, **precise location** and **notifications** when asked.

For a later version, install the new APK **over** the old one. Don't uninstall first: uninstalling deletes your saved API key and sector history.

## 3. Set up the app

1. **WDGWARS ACCESS:** enter your API key in **WDGWARS // ACCESS KEY** and tap **VERIFY UPLINK**.
2. Tap **LOGIN TO WDGWARS WEBSITE** and sign in.
   - You need this for sector details (tier lists), the skirmish/loss markers and the home Wi-Fi pre-load.
   - Close the login page when you're done.
3. In the **UPLINK** panel, under **HUD DEVICE**, pick **WATCH** or **CYD**, whichever you flashed.
4. Turn the HUD on near the phone. It shows a **six-digit code**. Enter that code in the **Android Bluetooth pairing** pop-up.
5. When it connects, the app shows **DRIVING SESSION // ACTIVE** by itself and the HUD fills in. There's no start button to press.

While driving you can switch apps or turn the screen off: the session keeps running in the background (Android shows a notification for it). **Swiping WDG // HUD away in Recents ends the session.** GPS and Bluetooth stop, and the HUD keeps showing its last data. The **STOP SESSION** button in the notification does the same.

Optional: paste your own `https://wdgwars.pl/card/….svg` address under **OPTIONAL // PUBLIC PROFILE CARD** to show your card at the top of the app.

## 4. Using the HUD

Read it only when it's safe. Stop before tapping through menus.

**The grid** (both HUDs) is north-up. The middle square is the sector you're in.
- **3×3:** each square shows its AP total and its top three tiers, e.g. `T2:350` means 350 APs in tier 2.
  - The coloured corner shows the **hardest** tier present.
  - The border colour is the gang that owns the sector.
- **5×5:** each square shows its AP total only, for a wider view.
- **`?`** means "no data yet", which isn't the same as zero.
- **Loss markers:** a small down-arrow in a square's top-left corner means your gang recently lost APs there:
  - grey: 25+ APs lost
  - yellow: 50+
  - orange: 100+
  - red: 500+

  Tap the square to see who took it and when. The phone, and the CYD, show these markers; the watch doesn't yet.
- **Arrow:** your direction of travel. It only updates while you're moving.

**Watch controls**

| To open | Do this |
| --- | --- |
| 5×5 | Swipe **left** (swipe right to go back) |
| SECTOR INTEL | Tap a square (tap again to go back) |
| OPERATOR | Swipe **up** |
| GANG | On OPERATOR, tap the gang name |
| SETTINGS | On OPERATOR, tap the gear |

Swipe **down** to back out.

**CYD controls**

| To open | Do this |
| --- | --- |
| 5×5 / 3×3 | Tap the **5x5** / **3x3** button on the right |
| SECTOR INTEL | Tap a square. Any tap goes back; any skirmish details show at the bottom of the page |
| OPERATOR | Tap **OPER**. Tap the boxed gang name for GANG; any other tap goes back to the grid |
| GANG | Any tap goes back to OPERATOR |
| SETTINGS | Tap **SET**: brightness, sector refresh age (30M / 60M / 240M), touch calibration, BACK |

**Settings → SECTOR SYNC** (30M / 60M / 240M) is how old a sector's AP details may get before the phone fetches them again. It doesn't make the phone fetch on a timer.

**On home Wi-Fi**, the app slowly pre-loads the 21×21 sectors around you, about one per second, so the area is ready before you drive. It stops by itself on mobile data.

### Optional: microSD card in the CYD

Put a microSD card in the CYD's slot (FAT32, 32 GB or smaller; any cheap card works) before powering it. The CYD then also saves sectors from earlier drives and the skirmish arrows on the card. After a power cut it comes back as you left it, with the grid, skirmishes, Operator and gang stats, even before the phone reconnects. Without a card it works exactly as before.

Leave the card in. If you take it out, the CYD carries on with its built-in storage.

## 5. Troubleshooting

| Problem | Try |
| --- | --- |
| HUD never connects | Check **HUD DEVICE** is set to the right board. Keep the phone unlocked and nearby, then tap **RECONNECT WATCH** / **RECONNECT CYD** in the app. On the watch, a short press of **BOOT** while it's disconnected makes it advertise again. |
| HUD restarted and the grid or loss markers are missing (CYD: no microSD card) | Wake and unlock the phone. Android pauses Bluetooth scanning while the screen is off, so the phone reconnects when you wake it. Then it resends everything within a few seconds. |
| Pairing fails | Use the code currently shown on the HUD, in Android's own pairing pop-up. If it still fails, remove the HUD under Android **Bluetooth settings** and pair again. |
| No sector details or loss markers | Sign in again with **LOGIN TO WDGWARS WEBSITE**. The website login expires now and then. |
| CYD taps land in the wrong place | **SET → CALIBRATE TOUCH**. |
| CYD screen is white | Flash the ST7789 firmware (step 1). |

## 6. Updating later

- **App:** install the new APK over the old one.
- **Firmware:** flash the **UPDATE** file at address **`0x10000`**, using the same web page. That keeps the HUD's pairing, touch calibration and saved data.
  - Flashing a FULL file at `0x0` again resets the HUD to a fresh install. Afterwards, remove the HUD in Android's Bluetooth settings and pair again.

## Privacy

Never share your **API key**, the **pairing code**, website login cookies, screenshots of your exact location, or app logs that contain them. When you report a problem, say which build you have (`BUILD_INFO.txt`), your phone model and what happened.
