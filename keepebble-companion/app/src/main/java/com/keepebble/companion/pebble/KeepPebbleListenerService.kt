package com.keepebble.companion.pebble

import android.os.PowerManager
import android.util.Log
import com.keepebble.companion.KeepebbleApplication
import com.keepebble.companion.pebble.WatchMessageProcessor.Companion.getUInt
import com.keepebble.core.protocol.PebbleProtocol
import io.rebble.pebblekit2.client.BasePebbleListenerService
import io.rebble.pebblekit2.common.model.PebbleDictionary
import io.rebble.pebblekit2.common.model.ReceiveResult
import io.rebble.pebblekit2.common.model.WatchIdentifier
import kotlinx.coroutines.launch
import java.util.UUID

/**
 * Background PebbleKitAndroid2 listener service bound by the Pebble companion app whenever
 * Keepebble opens, closes, or sends AppMessages. Dispatches work on applicationScope with a
 * bounded wakelock + on-demand foreground service promotion while the watchapp is open.
 */
class KeepPebbleListenerService : BasePebbleListenerService() {
    private val app: KeepebbleApplication
        get() = application as KeepebbleApplication

    override fun onAppOpened(watchappUUID: UUID, watch: WatchIdentifier) {
        if (watchappUUID != PebbleProtocol.WATCHAPP_UUID) return
        Log.d(TAG, "Keepebble opened on watch $watch")
        if (app.keepRepository.isSignedIn()) {
            KeepSyncForegroundService.startWatchSession(applicationContext)
            val pm = getSystemService(PowerManager::class.java)
            val wakeLock = runCatching {
                pm?.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "Keepebble:AppOpenPreSync")?.apply {
                    setReferenceCounted(false)
                    acquire(APP_OPEN_WAKELOCK_MS)
                }
            }.getOrNull()
            app.applicationScope.launch {
                try {
                    app.keepRepository.syncNow(silent = true)
                } finally {
                    if (wakeLock != null) {
                        runCatching {
                            if (wakeLock.isHeld) wakeLock.release()
                        }
                    }
                }
            }
        }
    }

    override fun onAppClosed(watchappUUID: UUID, watch: WatchIdentifier) {
        if (watchappUUID != PebbleProtocol.WATCHAPP_UUID) return
        Log.d(TAG, "Keepebble closed on watch $watch")
        KeepSyncForegroundService.scheduleSessionStop(applicationContext)
    }

    override suspend fun onMessageReceived(
        watchappUUID: UUID,
        data: PebbleDictionary,
        watch: WatchIdentifier,
    ): ReceiveResult {
        if (watchappUUID != PebbleProtocol.WATCHAPP_UUID) {
            return ReceiveResult.Ack
        }

        val msgType = data.getUInt(PebbleProtocol.KEY_MSG_TYPE)?.toUByte()
            ?: return ReceiveResult.Ack

        if (app.keepRepository.isSignedIn()) {
            KeepSyncForegroundService.startWatchSession(applicationContext)
        }

        // Dispatch on applicationScope so unbinding BasePebbleListenerService never cancels work.
        val pm = getSystemService(PowerManager::class.java)
        val wakeLock = runCatching {
            pm?.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "Keepebble:WatchSync")?.apply {
                setReferenceCounted(false)
                acquire(WAKELOCK_TIMEOUT_MS)
            }
        }.getOrNull()

        app.applicationScope.launch {
            try {
                app.watchMessageProcessor.handleMessage(msgType, data, watch)
            } finally {
                if (wakeLock != null) {
                    runCatching {
                        if (wakeLock.isHeld) wakeLock.release()
                    }
                }
            }
        }
        return ReceiveResult.Ack
    }

    companion object {
        private const val TAG = "KeepPebbleListener"
        private const val APP_OPEN_WAKELOCK_MS = 15_000L
        private const val WAKELOCK_TIMEOUT_MS = 25_000L
    }
}
