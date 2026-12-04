package com.example.wdghud

/**
 * Which time-critical WDGWars fetchers are running right now. The home
 * Wi-Fi area pre-load waits while any of them is busy, so the app never
 * keeps two portal requests open at once and the visible 5x5 goes first.
 */
internal object PortalBusy {
    /** MainActivity's authenticated WebView 5x5 prefetch. */
    @Volatile var activityPrefetch = false
    /** DrivingSessionService's background 5x5 lookahead. */
    @Volatile var serviceLookahead = false

    val any: Boolean get() = activityPrefetch || serviceLookahead
}
