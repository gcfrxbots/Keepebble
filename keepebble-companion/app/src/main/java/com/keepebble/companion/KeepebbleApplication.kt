package com.keepebble.companion

import android.app.Application
import android.util.Log
import com.keepebble.companion.data.CredentialStore
import com.keepebble.companion.data.KeepRepository
import com.keepebble.companion.pebble.EmulatorBridgeClient
import com.keepebble.companion.pebble.KeepPeriodicSyncWorker
import com.keepebble.companion.pebble.KeepSyncForegroundService
import com.keepebble.companion.pebble.WatchMessageProcessor
import com.keepebble.companion.pebble.WatchSyncDispatcher
import kotlinx.coroutines.CoroutineExceptionHandler
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob

class KeepebbleApplication : Application() {
    val applicationScope: CoroutineScope = CoroutineScope(
        SupervisorJob() + Dispatchers.IO + CoroutineExceptionHandler { _, err ->
            Log.e(TAG, "Uncaught application coroutine error", err)
        },
    )

    lateinit var credentialStore: CredentialStore
        private set

    lateinit var keepRepository: KeepRepository
        private set

    lateinit var emulatorBridgeClient: EmulatorBridgeClient
        private set

    lateinit var watchSyncDispatcher: WatchSyncDispatcher
        private set

    lateinit var watchMessageProcessor: WatchMessageProcessor
        private set

    override fun onCreate() {
        super.onCreate()
        credentialStore = CredentialStore(this)
        keepRepository = KeepRepository(
            store = credentialStore,
            externalScope = applicationScope,
            onAuthStateChanged = { signedIn ->
                if (signedIn) {
                    KeepPeriodicSyncWorker.schedule(this)
                } else {
                    KeepPeriodicSyncWorker.cancel(this)
                }
            },
        )
        emulatorBridgeClient = EmulatorBridgeClient(scope = applicationScope)
        watchSyncDispatcher = WatchSyncDispatcher(
            context = this,
            emulatorBridgeClient = emulatorBridgeClient,
            syncIntervalProvider = { credentialStore.getWatchPreferences().syncIntervalSeconds },
            kittyChanceBpsProvider = { credentialStore.getWatchPreferences().kittyChanceBps },
        )
        watchMessageProcessor = WatchMessageProcessor(
            repository = keepRepository,
            dispatcher = watchSyncDispatcher,
            backgroundScope = applicationScope,
        )
        emulatorBridgeClient.attachProcessor(watchMessageProcessor)

        if (keepRepository.isSignedIn()) {
            KeepPeriodicSyncWorker.schedule(this)
            if (credentialStore.getWatchPreferences().keepAliveServiceEnabled) {
                KeepSyncForegroundService.startAlwaysOn(this)
            }
        }
    }

    companion object {
        private const val TAG = "KeepebbleApp"
    }
}
