package com.keepebble.companion.clairvoyance

import android.content.Context
import android.content.SharedPreferences
import com.keepebble.core.clairvoyance.ClairvoyanceProtocol

data class ClairvoyanceSettings(
    val enabled: Boolean = true,
    val headingMode: Int = ClairvoyanceProtocol.HEADING_WATCH.toInt(),
    val maxPois: Int = 8,
    val useOsmFallback: Boolean = true,
)

class ClairvoyancePreferences(context: Context) {
    private val prefs: SharedPreferences =
        context.applicationContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)

    fun load(): ClairvoyanceSettings = ClairvoyanceSettings(
        enabled = prefs.getBoolean(KEY_ENABLED, true),
        headingMode = prefs.getInt(KEY_HEADING_MODE, ClairvoyanceProtocol.HEADING_WATCH.toInt())
            .coerceIn(0, 2),
        maxPois = prefs.getInt(KEY_MAX_POIS, 8).coerceIn(3, 12),
        useOsmFallback = prefs.getBoolean(KEY_USE_OSM_FALLBACK, true),
    )

    fun update(transform: (ClairvoyanceSettings) -> ClairvoyanceSettings): ClairvoyanceSettings {
        val next = transform(load())
        prefs.edit()
            .putBoolean(KEY_ENABLED, next.enabled)
            .putInt(KEY_HEADING_MODE, next.headingMode.coerceIn(0, 2))
            .putInt(KEY_MAX_POIS, next.maxPois.coerceIn(3, 12))
            .putBoolean(KEY_USE_OSM_FALLBACK, next.useOsmFallback)
            .apply()
        return next
    }

    companion object {
        private const val PREFS_NAME = "rxdev_clairvoyance_prefs"
        private const val KEY_ENABLED = "enabled"
        private const val KEY_HEADING_MODE = "heading_mode"
        private const val KEY_MAX_POIS = "max_pois"
        private const val KEY_USE_OSM_FALLBACK = "use_osm_fallback"
    }
}
