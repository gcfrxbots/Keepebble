package com.keepebble.companion

import android.app.Application
import android.util.Log
import com.keepebble.companion.data.CredentialStore
import com.keepebble.companion.data.KeepRepository
import com.keepebble.companion.pebble.EmulatorBridgeClient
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
        keepRepository = KeepRepository(credentialStore, externalScope = applicationScope)
        emulatorBridgeClient = EmulatorBridgeClient(scope = applicationScope)
        watchSyncDispatcher = WatchSyncDispatcher(
            context = this,
            emulatorBridgeClient = emulatorBridgeClient,
            syncIntervalProvider = { credentialStore.getWatchPreferences().syncIntervalSeconds },
            kittyChanceBpsProvider = { credentialStore.getWatchPreferences().kittyChanceBps },
        )
        watchMessageProcessor = WatchMessageProcessor(keepRepository, watchSyncDispatcher)
        emulatorBridgeClient.attachProcessor(watchMessageProcessor)

        if (credentialStore.getWatchPreferences().keepAliveServiceEnabled && keepRepository.isSignedIn()) {
            KeepSyncForegroundService.startAlwaysOn(this)
        }
    }

    companion object {
        private const val TAG = "KeepebbleApp"
    }
}
