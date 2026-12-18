package com.keepebble.companion

import android.app.Application
import android.util.Log
import com.keepebble.companion.clairvoyance.ClairvoyancePreferences
import com.keepebble.companion.core.ClairvoyanceModule
import com.keepebble.companion.core.KeepebbleModule
import com.keepebble.companion.core.ModuleStatus
import com.keepebble.companion.core.PebbleCoreRouter
import com.keepebble.companion.core.PebbleModuleSummary
import com.keepebble.companion.core.ShutterbeamModule
import com.keepebble.companion.data.CredentialStore
import com.keepebble.companion.data.KeepRepository
import com.keepebble.companion.pebble.EmulatorBridgeClient
import com.keepebble.companion.pebble.KeepPeriodicSyncWorker
import com.keepebble.companion.pebble.KeepSyncForegroundService
import com.keepebble.companion.pebble.WatchMessageProcessor
import com.keepebble.companion.pebble.WatchSyncDispatcher
import com.keepebble.companion.shutterbeam.ShutterbeamPreferences
import com.keepebble.companion.update.UpdateCheckWorker
import com.keepebble.companion.update.UpdateManager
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

    lateinit var shutterbeamPreferences: ShutterbeamPreferences
        private set

    lateinit var clairvoyancePreferences: ClairvoyancePreferences
        private set

    lateinit var emulatorBridgeClient: EmulatorBridgeClient
        private set

    lateinit var watchSyncDispatcher: WatchSyncDispatcher
        private set

    lateinit var watchMessageProcessor: WatchMessageProcessor
        private set

    lateinit var keepebbleModule: KeepebbleModule
        private set

    lateinit var shutterbeamModule: ShutterbeamModule
        private set

    lateinit var clairvoyanceModule: ClairvoyanceModule
        private set

    lateinit var pebbleCoreRouter: PebbleCoreRouter
        private set

    lateinit var updateManager: UpdateManager
        private set

    override fun onCreate() {
        super.onCreate()
        credentialStore = CredentialStore(this)
        shutterbeamPreferences = ShutterbeamPreferences(this)
        clairvoyancePreferences = ClairvoyancePreferences(this)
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
        emulatorBridgeClient = EmulatorBridgeClient(scope = applicationScope).apply {
            setBleThrottleBytesPerSec(shutterbeamPreferences.load().bleThrottleBytesPerSec)
        }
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

        pebbleCoreRouter = PebbleCoreRouter(
            scope = applicationScope,
            onWatchSessionStarted = {
                KeepSyncForegroundService.startWatchSession(this)
            },
            onAllWatchSessionsEnded = {
                KeepSyncForegroundService.scheduleSessionStop(this)
            },
        )
        keepebbleModule = KeepebbleModule(
            repository = keepRepository,
            processor = watchMessageProcessor,
            scope = applicationScope,
        )
        shutterbeamModule = ShutterbeamModule(
            context = this,
            prefs = shutterbeamPreferences,
            emulatorBridgeClient = emulatorBridgeClient,
            scope = applicationScope,
        )
        clairvoyanceModule = ClairvoyanceModule(
            context = this,
            prefs = clairvoyancePreferences,
            credentialStore = credentialStore,
            emulatorBridgeClient = emulatorBridgeClient,
            scope = applicationScope,
        )

        pebbleCoreRouter.registerModule(keepebbleModule)
        pebbleCoreRouter.registerModule(shutterbeamModule)
        pebbleCoreRouter.registerModule(clairvoyanceModule)
        pebbleCoreRouter.registerPlaceholder(
            PebbleModuleSummary(
                id = "slot_future_2",
                name = "Upcoming Pebble App",
                subtitle = "Reserved RxDev Module Slot",
                watchappUuid = null,
                status = ModuleStatus.COMING_SOON,
                statusLabel = "Open Slot",
                detailMetric = "Concurrent UUID routing ready",
                isEnabled = false,
                isPlaceholder = true,
            ),
        )

        emulatorBridgeClient.attachProcessor(watchMessageProcessor)
        emulatorBridgeClient.attachRouter(pebbleCoreRouter)

        if (keepRepository.isSignedIn()) {
            KeepPeriodicSyncWorker.schedule(this)
            if (credentialStore.getWatchPreferences().keepAliveServiceEnabled) {
                KeepSyncForegroundService.startAlwaysOn(this)
            }
        }

        updateManager = UpdateManager(this)
        if (updateManager.uiState.value.autoCheckEnabled) {
            UpdateCheckWorker.schedule(this)
        }
    }

    companion object {
        private const val TAG = "RxDevPebbleCoreApp"
    }
}
