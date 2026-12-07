package com.example.wdghud

import org.junit.Assert.assertEquals
import org.junit.Test

/** Gang card text rules. */
class PhoneGangTest {
    @Test fun numbersGroupLikeTheProfileCard() {
        assertEquals("2 146 695", GangCardText.grouped(2_146_695))
        assertEquals("0", GangCardText.grouped(0))
        assertEquals("--", GangCardText.grouped(-1))
    }

    @Test fun gangColourOrCyan() {
        assertEquals(0xFF48F5B1L, GangCardText.color("#48F5B1"))
        assertEquals(0xFF00EAF5L, GangCardText.color(""))
        assertEquals(0xFF00EAF5L, GangCardText.color("NONE"))
    }

    @Test fun longNamesShrink() {
        assertEquals(24, GangCardText.nameSp("SHORT"))
        assertEquals(15, GangCardText.nameSp("Dirty Digital Delinquents X"))
        assertEquals(19, GangCardText.nameSp("Dirty Digital Delinquents".take(24)))
    }
}
