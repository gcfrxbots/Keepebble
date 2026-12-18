package com.keepebble.companion.clairvoyance

import android.app.Notification
import android.content.ComponentName
import android.content.Context
import android.provider.Settings
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow

data class MapsNavigationSignal(
    val active: Boolean = false,
    val destinationHint: String? = null,
    val updatedAtMs: Long = 0L,
)

/**
 * Passively observes ongoing Google Maps turn-by-turn navigation notifications
 * so Clairvoyance can keep the active "Destination" Quest Marker on the watch
 * compass whenever navigation is active on the phone.
 */
class ClairvoyanceNavNotificationService : NotificationListenerService() {

    override fun onListenerConnected() {
        super.onListenerConnected()
        activeInstance = this
        syncFromActiveNotifications()
    }

    override fun onDestroy() {
        if (activeInstance === this) {
            activeInstance = null
        }
        super.onDestroy()
    }

    override fun onNotificationPosted(sbn: StatusBarNotification?) {
        if (sbn?.packageName != MAPS_PACKAGE) return
        if (isMapsNavigationNotification(sbn)) {
            val hint = extractDestinationHint(sbn.notification)
            _navState.value = MapsNavigationSignal(
                active = true,
                destinationHint = hint,
                updatedAtMs = System.currentTimeMillis(),
            )
        }
    }

    override fun onNotificationRemoved(sbn: StatusBarNotification?) {
        if (sbn?.packageName != MAPS_PACKAGE) return
        syncFromActiveNotifications()
    }

    private fun syncFromActiveNotifications() {
        val active = runCatching { activeNotifications }.getOrNull().orEmpty()
        val navSbn = active.firstOrNull { it.packageName == MAPS_PACKAGE && isMapsNavigationNotification(it) }
        if (navSbn != null) {
            _navState.value = MapsNavigationSignal(
                active = true,
                destinationHint = extractDestinationHint(navSbn.notification),
                updatedAtMs = System.currentTimeMillis(),
            )
        } else {
            _navState.value = MapsNavigationSignal(
                active = false,
                destinationHint = null,
                updatedAtMs = System.currentTimeMillis(),
            )
        }
    }

    companion object {
        const val MAPS_PACKAGE = "com.google.android.apps.maps"

        @Volatile
        private var activeInstance: ClairvoyanceNavNotificationService? = null

        private val _navState = MutableStateFlow(MapsNavigationSignal())
        val navState: StateFlow<MapsNavigationSignal> = _navState.asStateFlow()

        fun exitMapsNavigation(): Boolean {
            val service = activeInstance ?: return false
            val active = runCatching { service.activeNotifications }.getOrNull().orEmpty()
            val navSbn = active.firstOrNull {
                it.packageName == MAPS_PACKAGE && isMapsNavigationNotification(it)
            } ?: return false
            val exitAction = navSbn.notification?.actions?.firstOrNull { act ->
                val label = act.title?.toString()?.lowercase().orEmpty()
                label.contains("exit") || label.contains("stop")
            } ?: return false
            return runCatching {
                exitAction.actionIntent?.send()
                true
            }.getOrDefault(false)
        }

        fun isServiceEnabled(context: Context): Boolean {
            val flat = Settings.Secure.getString(
                context.contentResolver,
                "enabled_notification_listeners",
            ) ?: return false
            val target = ComponentName(context, ClairvoyanceNavNotificationService::class.java).flattenToString()
            return flat.split(':').any { it.equals(target, ignoreCase = true) }
        }

        internal fun isMapsNavigationNotification(sbn: StatusBarNotification): Boolean {
            val n = sbn.notification ?: return false
            if ((n.flags and Notification.FLAG_ONGOING_EVENT) == 0 && !sbn.isOngoing) return false

            val hasExitAction = n.actions?.any { act ->
                val label = act.title?.toString()?.lowercase().orEmpty()
                label.contains("exit") || label.contains("stop navigation")
            } == true
            if (hasExitAction) return true

            val extras = n.extras ?: return false
            val combined = buildString {
                append(extras.getCharSequence(Notification.EXTRA_TITLE) ?: "")
                append(' ')
                append(extras.getCharSequence(Notification.EXTRA_TEXT) ?: "")
                append(' ')
                append(extras.getCharSequence(Notification.EXTRA_SUB_TEXT) ?: "")
                append(' ')
                append(extras.getCharSequence(Notification.EXTRA_BIG_TEXT) ?: "")
            }.lowercase()

            return combined.contains("exit navigation") ||
                combined.contains("min") && (combined.contains("mi") || combined.contains("km")) ||
                combined.contains("rerouting")
        }

        internal fun extractDestinationHint(n: Notification): String? {
            val extras = n.extras ?: return null
            val candidates = listOfNotNull(
                extras.getCharSequence(Notification.EXTRA_SUB_TEXT)?.toString(),
                extras.getCharSequence(Notification.EXTRA_TEXT)?.toString(),
                extras.getCharSequence(Notification.EXTRA_BIG_TEXT)?.toString(),
            )
            for (raw in candidates) {
                val cleaned = raw.trim()
                if (cleaned.isEmpty()) continue
                val towardIdx = cleaned.indexOf("toward ", ignoreCase = true)
                if (towardIdx >= 0) {
                    val after = cleaned.substring(towardIdx + 7).substringBefore("·").substringBefore("\n").trim()
                    if (after.length >= 2) return after
                }
                val toIdx = cleaned.indexOf("To ", ignoreCase = false)
                if (toIdx == 0 && cleaned.length > 3) {
                    return cleaned.substring(3).substringBefore("·").trim()
                }
            }
            return null
        }
    }
}
