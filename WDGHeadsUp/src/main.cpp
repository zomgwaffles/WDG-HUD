#include <Arduino.h>
#include "BoardConfig.h"
#ifndef WDG_BOARD_CYD
#include "HWCDC.h"
#endif
#include "Display.h"
#include "Touch.h"
#include "Navigation.h"
#include "SectorModel.h"
#include "BleTransport.h"
#include "IdleAudio.h"
#include "LastGoodStore.h"
#include "GeoSectorCache.h"
#include "esp_heap_caps.h"
#include "ScreenSleepPolicy.h"
#ifdef WDG_BOARD_CYD
#include "CydStore.h"
const char* currentOperatorUsername();
#endif

#ifdef WDG_BOARD_CYD
// The CYD has no native USB; its USB port is a serial bridge on UART0.
#define USBSerial Serial
#else
HWCDC USBSerial;
#endif
Navigation navigation;
// Only the pairing passkey overlay is temporary; stored HUD data is intact.
static bool pairingOverlayVisible = false;
// Panel turns off after a quiet minute while no phone is connected over BLE.
static wdg::ScreenSleepPolicy screenSleep;
// The touch that wakes the panel must not also act as a tap or swipe.
static bool swallowTouchUntilRelease = false;
static uint32_t lastSeenTouchMs = 0;

static void updateScreenSleep() {
    const uint32_t nowMs = millis();
    bool activity = digitalRead(0) == LOW;  // BOOT button
    if (screenSleep.asleep()) {
        if (touchFingerDown()) {
            activity = true;
            swallowTouchUntilRelease = true;
        }
    } else if (touchLastActivityMs() != lastSeenTouchMs) {
        lastSeenTouchMs = touchLastActivityMs();
        activity = true;
    }
    switch (screenSleep.update(nowMs, bleIsConnected(), activity)) {
        case wdg::ScreenSleepPolicy::Action::Sleep:
            Serial.println("SCREEN_SLEEP no BLE session; panel off");
            setDisplayAsleep(true);
            break;
        case wdg::ScreenSleepPolicy::Action::Wake:
            Serial.println("SCREEN_WAKE");
            setDisplayAsleep(false);
            if (!pairingOverlayVisible) showScreen(navigation);
            break;
        default:
            break;
    }
    if (swallowTouchUntilRelease && !touchFingerDown()) swallowTouchUntilRelease = false;
}

void handleSerialNavigation() {
    while (USBSerial.available()) {
        char command = USBSerial.read();

        if (navigation.command(command)) {
            showScreen(navigation);
        }

        if (command == '1') USBSerial.println("3x3 view");
        if (command == '2') USBSerial.println("Card view");
        if (command == '3') USBSerial.println("Sector detail view");
        if (command == '5') USBSerial.println("5x5 cache inspection view");
        if (command == 'c') { startHudChecking(); USBSerial.println("CHECKING header demo"); }
        if (command == 'x') { stopHudChecking(); USBSerial.println("CHECKING stopped"); }
    }
}

void setup() {
    USBSerial.begin(115200);

    initializeDisplay();
    initializeTouch();
    initializeIdleAudio(); // Optional real ES7210 microphone; failure never blocks BLE.
    generate5x5SampleData();
#ifdef WDG_BOARD_CYD
    cydstore::begin();  // H8.55: optional microSD; absent card = NVS only
#endif
    // Restore last validated samples before the first screen is drawn.
    // Phone, BLE, GPS and network are NOT prerequisites to displaying them.
    const bool recoveredSnapshot = restoreLastGoodSnapshots();
    if (recoveredSnapshot) stopHudTicker(false);
    restoreGeoSectorCache();
#ifdef WDG_BOARD_CYD
    // Activity chip and loss markers, for the callsign just restored.
    cydstore::restorePersonal(currentOperatorUsername());
#endif
    int32_t savedNorth = 0, savedEast = 0;
    if (recoveredSnapshot) {
        // Last-good snapshot is written immediately at every successful commit;
        // the larger geographic cache is batched to reduce flash wear. It can
        // therefore be older. Keep the newer watch display, unchanged.
        geoCacheDeferDisplayUntilCenter();
    } else if (geoCacheCurrentCenter(savedNorth, savedEast)) {
        geoCacheRecenter(savedNorth, savedEast);
    }
    navigation.screen = SCREEN_3X3;

    showScreen(navigation);

    Serial.printf("Free heap before BLE: %u\n", ESP.getFreeHeap());
    Serial.printf(
        "Free internal heap: %u\n",
        heap_caps_get_free_size(MALLOC_CAP_INTERNAL)
    );
    Serial.printf(
        "Largest internal block: %u\n",
        heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)
    );
    Serial.flush();

    delay(1000);
    initializeBle();
    pinMode(0, INPUT_PULLUP); // BOOT button on both boards: GPIO0, active low. Do not hold while resetting.
    screenSleep = wdg::ScreenSleepPolicy(millis());
}

void loop() {
#ifndef WDG_BOARD_CYD
    // The CYD runs on USB power with no battery: its screen stays on.
    updateScreenSleep();
#endif
    if (!pairingOverlayVisible && !screenSleep.asleep() && !swallowTouchUntilRelease) {
        handleSerialNavigation();
        pollTouch(navigation);
    }

    // Process incoming CELL and LVL packets.
    pollBle();
    pollBleReconnectButton();
    uint32_t pairingPin = 0;
    if (takeBlePairingCode(pairingPin)) {
        pairingOverlayVisible = true;
        drawBlePairingCode(pairingPin);
    }
    if (consumeBlePairingFinished()) {
        pairingOverlayVisible = false;
        showScreen(navigation); // Restore unchanged 3x3/5x5 after pairing.
    }
    if (pairingOverlayVisible) {
        tickGeoSectorCache();
        delay(10);
        return;
    }

    if (consumeCheckingStop()) stopHudChecking();
    if (consumeCheckingStart()) startHudChecking();
    if (consumeTickerStart()) startHudTicker("SCANNING GRID");
    if (consumeTickerSync()) startHudSynchronizing();

    // The BLE receiver validates and commits one complete snapshot at END.
    const bool committed = consumeSectorUpdate();
    // New loss markers repaint only the tiles whose marker changed.
    const bool cacheChanged = consumeGeoCacheScreenUpdate() | consumeLossUpdate();
    const bool viewportCommitted = consumeViewportUpdate();
    const bool stopped = consumeTickerStop();
    if (committed) {
        stopHudTicker(false);
        // A newly committed atomic nine-sector snapshot may update the status
        // and every tile; this is one intentional full presentation update.
        showScreen(navigation);
        if (navigation.screen == SCREEN_3X3) startHudCompletion();
    } else if (cacheChanged) {
        // Geographic cache sectors arrive individually. Repaint only changed
        // grid cells, keeping the CO5300 panel and header steady.
        refreshCachedGridTiles(navigation);
    } else if (viewportCommitted) {
        // Geographic totals are atomic and need one redraw, never fake scan progress.
        if (navigation.screen == SCREEN_3X3 || navigation.screen == SCREEN_5X5 ||
            navigation.screen == SCREEN_DETAIL)
            showScreen(navigation);
    } else if (stopped) {
        stopHudTicker(true); // Failed or interrupted uplink: no COMPLETE.
    }
    tickGeoSectorCache(); // Coalesced wear-conscious flash persistence.
#ifdef WDG_BOARD_CYD
    cydstore::tick();     // Loss saves and SD remount retries.
#endif
    if (!screenSleep.asleep()) {
        // Panel off: skip animation/icon repaints (and the idle microphone).
        // Waking repaints the whole current screen.
        tickHudTicker(); // Only repaint the subtitle when its state changes.
        tickConnectionIcons();
        tickLiveHeading(); // GPS redraws the center-tile arrow, never the header.
    }

    delay(10);
}