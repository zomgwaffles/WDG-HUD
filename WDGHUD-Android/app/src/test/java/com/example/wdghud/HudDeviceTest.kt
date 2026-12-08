package com.example.wdghud

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class HudDeviceTest {
    @Test fun advertisedNamesMatchOnlyTheirOwnDevice() {
        assertTrue(HudDevice.WATCH.matches("WDG HUD"))
        assertFalse(HudDevice.WATCH.matches("WDG HUD CYD"))
        assertTrue(HudDevice.CYD.matches("WDG HUD CYD"))
        assertFalse(HudDevice.CYD.matches("WDG HUD"))
        assertFalse(HudDevice.WATCH.matches(null))
        assertFalse(HudDevice.CYD.matches("wdg hud cyd"))
    }

    @Test fun storedChoiceRoundTripsAndDefaultsToWatch() {
        assertEquals(HudDevice.CYD, HudDevice.fromStored("CYD"))
        assertEquals(HudDevice.WATCH, HudDevice.fromStored("WATCH"))
        assertEquals(HudDevice.WATCH, HudDevice.fromStored(null))
        assertEquals(HudDevice.WATCH, HudDevice.fromStored("TOASTER"))
    }
}
