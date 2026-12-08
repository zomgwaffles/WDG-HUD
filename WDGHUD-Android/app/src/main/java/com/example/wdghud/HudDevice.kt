package com.example.wdghud

import android.content.Context

/**
 * Which HUD hardware the app pairs with. Both run the same firmware and
 * Bluetooth protocol; they differ only in the name they advertise, so the
 * user can own both and pick one in the app.
 */
enum class HudDevice(val bleName: String, val label: String, val spoken: String) {
    WATCH("WDG HUD", "WATCH", "watch"),
    CYD("WDG HUD CYD", "CYD", "CYD");

    /** True when a scan result's advertised name is this device. */
    fun matches(advertisedName: String?): Boolean = advertisedName == bleName

    companion object {
        private const val PREFS = "wdghud_hud_device"
        private const val KEY = "kind"

        /** A missing or unknown stored value means the watch, as before the CYD. */
        fun fromStored(raw: String?): HudDevice = values().firstOrNull { it.name == raw } ?: WATCH

        fun load(context: Context): HudDevice = fromStored(
            context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getString(KEY, null)
        )

        fun save(context: Context, device: HudDevice) {
            context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
                .putString(KEY, device.name).apply()
        }
    }
}
