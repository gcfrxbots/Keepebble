package com.keepebble.companion.data

import android.content.Context
import android.content.SharedPreferences
import android.util.Log
import androidx.security.crypto.EncryptedSharedPreferences
import androidx.security.crypto.MasterKey
import com.keepebble.core.auth.GpsOAuthClient
import com.keepebble.core.keep.KeepStateSnapshot
import com.keepebble.core.keep.NewItemPlacement
import kotlinx.serialization.encodeToString
import kotlinx.serialization.json.Json
import java.io.File

data class StoredCredentials(
    val email: String,
    val masterToken: String,
    val androidId: String,
)

data class WatchPreferences(
    val defaultListId: String? = null,
    val enabledListIds: Set<String> = emptySet(), // empty = all active checklists visible
    val showCheckedOnWatch: Boolean = true,
    val newItemPlacement: NewItemPlacement = NewItemPlacement.TOP,
    val lastSyncEpochMs: Long = 0L,
    val recentListIds: List<String> = emptyList(),
    val keepAliveServiceEnabled: Boolean = false,
)

class CredentialStore(context: Context) {
    private val appContext = context.applicationContext
    private val json = Json { ignoreUnknownKeys = true }

    private val encryptedPrefs: SharedPreferences by lazy {
        createEncryptedPrefsWithRecovery()
    }

    private fun createEncryptedPrefsWithRecovery(): SharedPreferences {
        fun buildEncrypted(): SharedPreferences {
            val masterKey = MasterKey.Builder(appContext)
                .setKeyScheme(MasterKey.KeyScheme.AES256_GCM)
                .build()
            return EncryptedSharedPreferences.create(
                appContext,
                SECRETS_PREFS_NAME,
                masterKey,
                EncryptedSharedPreferences.PrefKeyEncryptionScheme.AES256_SIV,
                EncryptedSharedPreferences.PrefValueEncryptionScheme.AES256_GCM,
            )
        }

        return try {
            buildEncrypted()
        } catch (firstErr: Throwable) {
            Log.w(TAG, "EncryptedSharedPreferences recovery triggered", firstErr)
            runCatching { appContext.deleteSharedPreferences(SECRETS_PREFS_NAME) }
            try {
                buildEncrypted()
            } catch (secondErr: Throwable) {
                Log.e(TAG, "Falling back to private SharedPreferences", secondErr)
                appContext.getSharedPreferences("${SECRETS_PREFS_NAME}_fallback", Context.MODE_PRIVATE)
            }
        }
    }

    private val settingsPrefs: SharedPreferences by lazy {
        appContext.getSharedPreferences("keepebble_settings", Context.MODE_PRIVATE)
    }

    private val cacheFile: File
        get() = File(appContext.filesDir, "keep_state_cache.json")

    fun getOrCreateAndroidId(): String {
        val existing = encryptedPrefs.getString(KEY_ANDROID_ID, null)
        if (!existing.isNullOrBlank()) return existing
        val generated = GpsOAuthClient.generateAndroidId()
        encryptedPrefs.edit().putString(KEY_ANDROID_ID, generated).apply()
        return generated
    }

    fun getCredentials(): StoredCredentials? {
        val email = encryptedPrefs.getString(KEY_EMAIL, null)
        val masterToken = encryptedPrefs.getString(KEY_MASTER_TOKEN, null)
        if (email.isNullOrBlank() || masterToken.isNullOrBlank()) return null
        return StoredCredentials(
            email = email,
            masterToken = masterToken,
            androidId = getOrCreateAndroidId(),
        )
    }

    fun saveCredentials(email: String, masterToken: String) {
        val androidId = getOrCreateAndroidId()
        encryptedPrefs.edit()
            .putString(KEY_EMAIL, email.trim())
            .putString(KEY_MASTER_TOKEN, masterToken.trim())
            .putString(KEY_ANDROID_ID, androidId)
            .apply()
    }

    fun clearCredentials() {
        encryptedPrefs.edit()
            .remove(KEY_EMAIL)
            .remove(KEY_MASTER_TOKEN)
            .apply()
        clearSnapshot()
    }

    fun getWatchPreferences(): WatchPreferences {
        val placementName = settingsPrefs.getString(KEY_NEW_ITEM_PLACEMENT, NewItemPlacement.TOP.name)
        val placement = runCatching { NewItemPlacement.valueOf(placementName ?: "TOP") }
            .getOrDefault(NewItemPlacement.TOP)
        val recentIds = runCatching {
            val raw = settingsPrefs.getString(KEY_RECENT_LIST_IDS, null)
            if (raw.isNullOrBlank()) emptyList() else json.decodeFromString<List<String>>(raw)
        }.getOrDefault(emptyList())
        return WatchPreferences(
            defaultListId = settingsPrefs.getString(KEY_DEFAULT_LIST_ID, null),
            enabledListIds = settingsPrefs.getStringSet(KEY_ENABLED_LIST_IDS, emptySet()).orEmpty().toSet(),
            showCheckedOnWatch = settingsPrefs.getBoolean(KEY_SHOW_CHECKED, true),
            newItemPlacement = placement,
            lastSyncEpochMs = settingsPrefs.getLong(KEY_LAST_SYNC_MS, 0L),
            recentListIds = recentIds,
            keepAliveServiceEnabled = settingsPrefs.getBoolean(KEY_KEEP_ALIVE_SERVICE, false),
        )
    }

    fun updateWatchPreferences(transform: (WatchPreferences) -> WatchPreferences): WatchPreferences {
        val updated = transform(getWatchPreferences())
        settingsPrefs.edit()
            .putString(KEY_DEFAULT_LIST_ID, updated.defaultListId)
            .putStringSet(KEY_ENABLED_LIST_IDS, updated.enabledListIds)
            .putBoolean(KEY_SHOW_CHECKED, updated.showCheckedOnWatch)
            .putString(KEY_NEW_ITEM_PLACEMENT, updated.newItemPlacement.name)
            .putLong(KEY_LAST_SYNC_MS, updated.lastSyncEpochMs)
            .putString(KEY_RECENT_LIST_IDS, json.encodeToString(updated.recentListIds))
            .putBoolean(KEY_KEEP_ALIVE_SERVICE, updated.keepAliveServiceEnabled)
            .apply()
        return updated
    }

    fun saveSnapshot(snapshot: KeepStateSnapshot) {
        runCatching {
            val tmp = File(appContext.filesDir, "keep_state_cache.json.tmp")
            tmp.writeText(json.encodeToString(snapshot))
            if (!tmp.renameTo(cacheFile)) {
                tmp.copyTo(cacheFile, overwrite = true)
                tmp.delete()
            }
        }
    }

    fun loadSnapshot(): KeepStateSnapshot? = runCatching {
        if (!cacheFile.exists()) return null
        json.decodeFromString<KeepStateSnapshot>(cacheFile.readText())
    }.getOrNull()

    fun clearSnapshot() {
        runCatching {
            if (cacheFile.exists()) cacheFile.delete()
        }
    }

    companion object {
        private const val TAG = "CredentialStore"
        private const val SECRETS_PREFS_NAME = "keepebble_secrets"
        private const val KEY_EMAIL = "google_email"
        private const val KEY_MASTER_TOKEN = "google_master_token"
        private const val KEY_ANDROID_ID = "android_id"
        private const val KEY_DEFAULT_LIST_ID = "default_list_id"
        private const val KEY_ENABLED_LIST_IDS = "enabled_list_ids"
        private const val KEY_SHOW_CHECKED = "show_checked"
        private const val KEY_NEW_ITEM_PLACEMENT = "new_item_placement"
        private const val KEY_LAST_SYNC_MS = "last_sync_ms"
        private const val KEY_RECENT_LIST_IDS = "recent_list_ids"
        private const val KEY_KEEP_ALIVE_SERVICE = "keep_alive_service"
    }
}
