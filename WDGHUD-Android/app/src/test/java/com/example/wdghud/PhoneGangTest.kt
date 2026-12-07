package com.example.wdghud

import com.example.wdghud.PhoneHudMirror as M
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

/** Phone GANG / MEMBERS screens pick what Display.cpp draws. */
class PhoneGangTest {
    @Test fun unknownNumbersShowDashes() {
        assertEquals("--", M.teamNumber(-1))
        assertEquals("0", M.teamNumber(0))
        assertEquals("1234", M.teamNumber(1234))
    }

    @Test fun gangColourMatchesTheWatch() {
        assertEquals(M.CYAN_AP, M.teamColor565(""))
        assertEquals(M.CYAN_AP, M.teamColor565("NONE"))
        assertEquals(0xF800, M.teamColor565("#FF0000"))
        assertEquals(0x07E0, M.teamColor565("#00FF00"))
    }

    @Test fun shortNameIsLargeOnOneLine() {
        val l = M.teamNameLines("DIRTY DIGITAL DELINQUENTS")
        assertEquals(2, l.size)
        assertNull(l.line2)
        assertEquals(105, M.teamRankY("DIRTY DIGITAL DELINQUENTS"))
    }

    @Test fun longNameShrinksAndWrapsAtASpace() {
        val name = "THE VERY LONG GANG NAME THAT KEEPS GOING ON AND ON FOREVER"  // 58 chars
        val l = M.teamNameLines(name)
        assertEquals(1, l.size)
        assertEquals("THE VERY LONG GANG NAME THAT KEEPS GOING ON AND ON", l.line1)
        assertEquals("FOREVER", l.line2)
        assertEquals(124, M.teamRankY(name))
    }

    @Test fun fourMembersPerPageLikeThePhoneSends() {
        assertEquals(1, M.memberPages(0))
        assertEquals(1, M.memberPages(4))
        assertEquals(3, M.memberPages(9))
    }

    @Test fun roles() {
        assertEquals("MEMBER", M.roleName(0))
        assertEquals("OFFICER", M.roleName(1))
        assertEquals("OWNER", M.roleName(2))
    }
}
