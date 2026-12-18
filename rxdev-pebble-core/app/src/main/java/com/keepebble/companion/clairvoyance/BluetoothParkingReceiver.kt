package com.keepebble.companion.clairvoyance

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.location.Location
import android.location.LocationManager
import android.os.Build
import android.os.CancellationSignal
import android.util.Log
import androidx.core.content.ContextCompat
import androidx.core.content.IntentCompat
import com.keepebble.companion.KeepebbleApplication
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withTimeoutOrNull
import kotlin.coroutines.resume

/**
 * Listens for Bluetooth ACL connect/disconnect events for the user's selected car device.
 * - On disconnect: captures the current location as the saved parking spot.
 * - On reconnect: schedules [ParkingClearWorker] to clear parking if connected >= 2 minutes.
 */
class BluetoothParkingReceiver : BroadcastReceiver() {

    override fun onReceive(context: Context, intent: Intent?) {
        val action = intent?.action ?: return
        if (action != BluetoothDevice.ACTION_ACL_CONNECTED &&
            action != BluetoothDevice.ACTION_ACL_DISCONNECTED
        ) {
            return
        }

        val appCtx = context.applicationContext
        val prefs = ClairvoyancePreferences(appCtx)
        val settings = prefs.load()
        val targetAddr = settings.parkingBtAddress?.trim().orEmpty()
        if (targetAddr.isEmpty()) return

        val device = IntentCompat.getParcelableExtra(intent, BluetoothDevice.EXTRA_DEVICE, BluetoothDevice::class.java)
            ?: return
        val deviceAddr = runCatching { device.address }.getOrNull().orEmpty()
        if (!deviceAddr.equals(targetAddr, ignoreCase = true)) return

        val module = (appCtx as? KeepebbleApplication)?.clairvoyanceModule
        val now = System.currentTimeMillis()

        when (action) {
            BluetoothDevice.ACTION_ACL_CONNECTED -> {
                val updated = prefs.update { cur ->
                    val since = if (cur.parkingBtConnectedSinceMs > 0L) cur.parkingBtConnectedSinceMs else now
                    cur.copy(parkingBtConnectedSinceMs = since)
                }
                if (updated.hasSavedParking) {
                    ParkingClearWorker.schedule(appCtx, ParkingClearWorker.CLEAR_DELAY_MS)
                }
                module?.onParkingStateChanged()
            }

            BluetoothDevice.ACTION_ACL_DISCONNECTED -> {
                ParkingClearWorker.cancel(appCtx)
                prefs.update { cur -> cur.copy(parkingBtConnectedSinceMs = 0L) }

                val pending = goAsync()
                CoroutineScope(Dispatchers.IO).launch {
                    try {
                        val loc = captureBestParkingLocation(appCtx, timeoutMs = 5_000L)
                        if (loc != null) {
                            prefs.update { cur ->
                                cur.copy(
                                    savedParkingLat = loc.latitude,
                                    savedParkingLon = loc.longitude,
                                    savedParkingAtMs = System.currentTimeMillis(),
                                    parkingBtConnectedSinceMs = 0L,
                                )
                            }
                            Log.i(TAG, "Saved parking location on BT disconnect ($deviceAddr)")
                        } else {
                            Log.w(TAG, "BT disconnected ($deviceAddr) but no location was available")
                        }
                        module?.onParkingStateChanged()
                    } catch (t: Throwable) {
                        Log.w(TAG, "Error handling BT parking disconnect", t)
                    } finally {
                        pending.finish()
                    }
                }
            }
        }
    }

    companion object {
        private const val TAG = "BtParkingReceiver"

        @SuppressLint("MissingPermission")
        suspend fun captureBestParkingLocation(context: Context, timeoutMs: Long = 5_000L): Location? {
            val appCtx = context.applicationContext
            val hasFine = ContextCompat.checkSelfPermission(
                appCtx,
                Manifest.permission.ACCESS_FINE_LOCATION,
            ) == PackageManager.PERMISSION_GRANTED
            val hasCoarse = ContextCompat.checkSelfPermission(
                appCtx,
                Manifest.permission.ACCESS_COARSE_LOCATION,
            ) == PackageManager.PERMISSION_GRANTED
            if (!hasFine && !hasCoarse) return null

            val lm = appCtx.getSystemService(LocationManager::class.java) ?: return null

            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                val providers = buildList {
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                        add(LocationManager.FUSED_PROVIDER)
                    }
                    add(LocationManager.GPS_PROVIDER)
                    add(LocationManager.NETWORK_PROVIDER)
                }
                for (provider in providers) {
                    val enabled = runCatching { lm.isProviderEnabled(provider) }.getOrDefault(false)
                    if (!enabled) continue
                    val fresh = requestSingleCurrentLocation(appCtx, lm, provider, timeoutMs)
                    if (fresh != null) return fresh
                }
            }

            return buildList {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                    runCatching { lm.getLastKnownLocation(LocationManager.FUSED_PROVIDER) }.getOrNull()?.let(::add)
                }
                runCatching { lm.getLastKnownLocation(LocationManager.GPS_PROVIDER) }.getOrNull()?.let(::add)
                runCatching { lm.getLastKnownLocation(LocationManager.NETWORK_PROVIDER) }.getOrNull()?.let(::add)
                runCatching { lm.getLastKnownLocation(LocationManager.PASSIVE_PROVIDER) }.getOrNull()?.let(::add)
            }.maxByOrNull { it.time }
        }

        @SuppressLint("MissingPermission")
        private suspend fun requestSingleCurrentLocation(
            context: Context,
            lm: LocationManager,
            provider: String,
            timeoutMs: Long,
        ): Location? {
            if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) return null
            return withTimeoutOrNull(timeoutMs) {
                suspendCancellableCoroutine { cont ->
                    val signal = CancellationSignal()
                    cont.invokeOnCancellation { runCatching { signal.cancel() } }
                    try {
                        lm.getCurrentLocation(
                            provider,
                            signal,
                            ContextCompat.getMainExecutor(context),
                        ) { loc ->
                            if (cont.isActive) cont.resume(loc)
                        }
                    } catch (_: Throwable) {
                        if (cont.isActive) cont.resume(null)
                    }
                }
            }
        }
    }
}
