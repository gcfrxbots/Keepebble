package com.keepebble.companion.clairvoyance

import android.content.Context
import android.content.SharedPreferences
import com.keepebble.core.clairvoyance.ClairvoyanceProtocol

data class ClairvoyanceSettings(
    val enabled: Boolean = true,
    val headingMode: Int = ClairvoyanceProtocol.HEADING_WATCH.toInt(),
    val maxPois: Int = 24,
    val useOsmFallback: Boolean = true,
    val priorityOrderIds: List<String> = ClairvoyanceProtocol.PoiCategory.DEFAULT_ORDER.map { it.id },
) {
    fun resolvedPriorityOrder(): List<ClairvoyanceProtocol.PoiCategory> =
        normalizePriorityIds(priorityOrderIds).mapNotNull { ClairvoyanceProtocol.PoiCategory.fromId(it) }

    companion object {
        fun normalizePriorityIds(rawIds: List<String>): List<String> {
            val validIds = ClairvoyanceProtocol.PoiCategory.DEFAULT_ORDER.map { it.id }
            val result = ArrayList<String>(validIds.size)
            for (id in rawIds) {
                val cat = ClairvoyanceProtocol.PoiCategory.fromId(id)
                if (cat != null && !result.contains(cat.id)) {
                    result.add(cat.id)
                }
            }
            for (fallback in validIds) {
                if (!result.contains(fallback)) {
                    result.add(fallback)
                }
            }
            return result
        }
    }
}

class ClairvoyancePreferences(context: Context) {
    private val prefs: SharedPreferences =
        context.applicationContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)

    fun load(): ClairvoyanceSettings {
        val rawOrder = prefs.getString(KEY_PRIORITY_ORDER, null)
            ?.split(',')
            ?.map { it.trim() }
            ?.filter { it.isNotEmpty() }
            ?: ClairvoyanceProtocol.PoiCategory.DEFAULT_ORDER.map { it.id }
        return ClairvoyanceSettings(
            enabled = prefs.getBoolean(KEY_ENABLED, true),
            headingMode = prefs.getInt(KEY_HEADING_MODE, ClairvoyanceProtocol.HEADING_WATCH.toInt())
                .coerceIn(0, 2),
            maxPois = prefs.getInt(KEY_MAX_POIS, 24).coerceIn(6, 36),
            useOsmFallback = prefs.getBoolean(KEY_USE_OSM_FALLBACK, true),
            priorityOrderIds = ClairvoyanceSettings.normalizePriorityIds(rawOrder),
        )
    }

    fun update(transform: (ClairvoyanceSettings) -> ClairvoyanceSettings): ClairvoyanceSettings {
        val rawNext = transform(load())
        val normalizedOrder = ClairvoyanceSettings.normalizePriorityIds(rawNext.priorityOrderIds)
        val next = rawNext.copy(
            headingMode = rawNext.headingMode.coerceIn(0, 2),
            maxPois = rawNext.maxPois.coerceIn(6, 36),
            priorityOrderIds = normalizedOrder,
        )
        prefs.edit()
            .putBoolean(KEY_ENABLED, next.enabled)
            .putInt(KEY_HEADING_MODE, next.headingMode)
            .putInt(KEY_MAX_POIS, next.maxPois)
            .putBoolean(KEY_USE_OSM_FALLBACK, next.useOsmFallback)
            .putString(KEY_PRIORITY_ORDER, normalizedOrder.joinToString(","))
            .apply()
        return next
    }

    companion object {
        private const val PREFS_NAME = "rxdev_clairvoyance_prefs"
        private const val KEY_ENABLED = "enabled"
        private const val KEY_HEADING_MODE = "heading_mode"
        private const val KEY_MAX_POIS = "max_pois"
        private const val KEY_USE_OSM_FALLBACK = "use_osm_fallback"
        private const val KEY_PRIORITY_ORDER = "priority_order"
    }
}
