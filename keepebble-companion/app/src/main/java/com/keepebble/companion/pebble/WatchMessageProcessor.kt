package com.keepebble.companion.pebble

import android.util.Log
import com.keepebble.companion.data.KeepRepository
import com.keepebble.core.auth.KeepAuthException
import com.keepebble.core.keep.KeepChecklist
import com.keepebble.core.protocol.PebbleProtocol
import io.rebble.pebblekit2.common.model.PebbleDictionary
import io.rebble.pebblekit2.common.model.PebbleDictionaryItem
import io.rebble.pebblekit2.common.model.WatchIdentifier
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock

/**
 * Shared Watch -> Phone AppMessage handler used by both PebbleKitAndroid2 (KeepPebbleListenerService)
 * and the dev EmulatorBridgeClient.
 */
class WatchMessageProcessor(
    private val repository: KeepRepository,
    private val dispatcher: WatchSyncDispatcher,
) {
    private val stateMutex = Mutex()
    private val cachedListFingerprints = LinkedHashMap<String, String>()
    private val cachedListItemCaps = HashMap<String, Int>()
    private var lastSentMetaFingerprint: String? = null

    suspend fun handleMessage(
        msgType: UByte,
        data: PebbleDictionary,
        watch: WatchIdentifier?,
    ) {
        try {
            handleMessageInternal(msgType, data, watch)
        } catch (ce: CancellationException) {
            throw ce
        } catch (t: Throwable) {
            Log.e(TAG, "Watch message handling failed ($msgType)", t)
        }
    }

    private suspend fun handleMessageInternal(
        msgType: UByte,
        data: PebbleDictionary,
        watch: WatchIdentifier?,
    ) {
        if (!repository.isSignedIn()) {
            dispatcher.sendStatus(
                status = PebbleProtocol.STATUS_AUTH_REQUIRED,
                message = "Sign in on phone",
                targetWatch = watch,
            )
            return
        }

        when (msgType) {
            PebbleProtocol.MSG_W2P_INIT -> {
                val preferredHash = data.getUInt(PebbleProtocol.KEY_LIST_HASH)
                handleInit(preferredHash, watch)
            }
            PebbleProtocol.MSG_W2P_REFRESH -> {
                val listHash = data.getUInt(PebbleProtocol.KEY_LIST_HASH)
                handleManualRefresh(listHash, watch)
            }
            PebbleProtocol.MSG_W2P_SILENT_REFRESH -> {
                val listHash = data.getUInt(PebbleProtocol.KEY_LIST_HASH)
                handleSilentRefresh(listHash, watch)
            }
            PebbleProtocol.MSG_W2P_SELECT_LIST -> {
                val listHash = data.getUInt(PebbleProtocol.KEY_LIST_HASH)
                val cached = repository.getCachedChecklists()
                val initialVisible = repository.getWatchVisibleLists(cached)
                val chosen = repository.resolveActiveList(initialVisible, listHash)
                if (chosen != null) {
                    repository.recordListOpened(chosen.id)
                    val reorderedVisible = repository.getWatchVisibleLists(cached)
                    val showChecked = repository.getWatchPreferences().showCheckedOnWatch

                    val needsChosenStream = stateMutex.withLock {
                        val totalItems = chosen.orderedForWatch(includeChecked = showChecked).size
                        val prevCap = cachedListItemCaps[chosen.id] ?: 0
                        val expectedFp = computeListItemsFingerprint(
                            chosen,
                            showChecked,
                            minOf(PebbleProtocol.MAX_ITEMS, totalItems),
                        )
                        val hasFullChosen = cachedListFingerprints[chosen.id] == expectedFp &&
                            (totalItems <= prevCap || prevCap >= PebbleProtocol.MAX_ITEMS)
                        !hasFullChosen
                    }

                    val toStream = if (needsChosenStream) listOf(chosen) else emptyList()
                    dispatcher.sendListsAndPreloadedItems(
                        visibleLists = reorderedVisible,
                        activeList = chosen,
                        listsToStream = toStream,
                        includeListMeta = true,
                        showChecked = showChecked,
                        targetWatch = watch,
                    )
                    recordStreamedState(reorderedVisible, chosen, toStream, includeListMeta = true, showChecked)
                }
            }
            PebbleProtocol.MSG_W2P_TOGGLE_ITEM -> {
                val listHash = data.getUInt(PebbleProtocol.KEY_LIST_HASH) ?: 0u
                val itemHash = data.getUInt(PebbleProtocol.KEY_ITEM_HASH) ?: return
                val checked = (data.getUInt(PebbleProtocol.KEY_CHECKED) ?: 0u) != 0u

                repository.toggleItemByHash(listHash, itemHash, checked)
                    .onSuccess { updatedList ->
                        if (updatedList != null) {
                            val prefs = repository.getWatchPreferences()
                            val visible = repository.getWatchVisibleLists(repository.getCachedChecklists())
                            val active = repository.resolveActiveList(visible, listHash) ?: updatedList
                            recordStreamedState(visible, active, listOf(updatedList), includeListMeta = true, prefs.showCheckedOnWatch)
                            dispatcher.sendStatus(PebbleProtocol.STATUS_OK, null, watch)
                        }
                    }
                    .onFailure { err ->
                        Log.w(TAG, "Toggle item failed", err)
                        sendErrorToWatch(err, watch)
                    }
            }
            PebbleProtocol.MSG_W2P_ADD_ITEM -> {
                val listHash = data.getUInt(PebbleProtocol.KEY_LIST_HASH) ?: 0u
                val rawText = data.getText(PebbleProtocol.KEY_TEXT).orEmpty()
                val text = sanitizeVoiceText(rawText)
                if (text.isEmpty()) return

                repository.addItemByListHash(listHash, text)
                    .onSuccess { updatedList ->
                        if (updatedList != null) {
                            val prefs = repository.getWatchPreferences()
                            val visible = repository.getWatchVisibleLists(repository.getCachedChecklists())
                            dispatcher.sendListsAndPreloadedItems(
                                visibleLists = visible,
                                activeList = updatedList,
                                listsToStream = listOf(updatedList),
                                includeListMeta = true,
                                showChecked = prefs.showCheckedOnWatch,
                                targetWatch = watch,
                            )
                            recordStreamedState(visible, updatedList, listOf(updatedList), includeListMeta = true, prefs.showCheckedOnWatch)
                        }
                    }
                    .onFailure { err ->
                        Log.w(TAG, "Add item failed", err)
                        sendErrorToWatch(err, watch)
                    }
            }
        }
    }

    private suspend fun handleInit(
        requestedListHash: UInt?,
        watch: WatchIdentifier?,
    ) {
        stateMutex.withLock {
            lastSentMetaFingerprint = null
            cachedListFingerprints.clear()
            cachedListItemCaps.clear()
        }

        var prefs = repository.getWatchPreferences()
        val cached = repository.getCachedChecklists()
        if (cached.isNotEmpty()) {
            val initialVisible = repository.getWatchVisibleLists(cached)
            val active = repository.resolveActiveList(initialVisible, requestedListHash)
            if (active != null && prefs.recentListIds.isEmpty()) {
                repository.recordListOpened(active.id)
                prefs = repository.getWatchPreferences()
            }
            val visible = repository.getWatchVisibleLists(cached)
            dispatcher.sendListsAndPreloadedItems(
                visibleLists = visible,
                activeList = active,
                listsToStream = visible,
                includeListMeta = true,
                showChecked = prefs.showCheckedOnWatch,
                targetWatch = watch,
            )
            recordStreamedState(visible, active, visible, includeListMeta = true, prefs.showCheckedOnWatch)
        } else {
            dispatcher.sendStatus(PebbleProtocol.STATUS_SYNCING, "Syncing...", watch)
        }

        repository.syncNow()
            .onSuccess { fresh ->
                var latestPrefs = repository.getWatchPreferences()
                val initialVisible = repository.getWatchVisibleLists(fresh)
                val active = repository.resolveActiveList(initialVisible, requestedListHash)
                if (active != null && latestPrefs.recentListIds.isEmpty()) {
                    repository.recordListOpened(active.id)
                    latestPrefs = repository.getWatchPreferences()
                }
                val visible = repository.getWatchVisibleLists(fresh)
                val (metaChanged, changedLists) = diffAgainstCache(
                    visible,
                    active,
                    latestPrefs.showCheckedOnWatch,
                )
                if (!metaChanged && changedLists.isEmpty()) {
                    dispatcher.sendStatus(PebbleProtocol.STATUS_OK, null, watch)
                } else {
                    dispatcher.sendListsAndPreloadedItems(
                        visibleLists = visible,
                        activeList = active,
                        listsToStream = changedLists,
                        includeListMeta = metaChanged,
                        showChecked = latestPrefs.showCheckedOnWatch,
                        targetWatch = watch,
                    )
                    recordStreamedState(visible, active, changedLists, metaChanged, latestPrefs.showCheckedOnWatch)
                }
            }
            .onFailure { err ->
                Log.w(TAG, "Keep sync failed on init", err)
                sendErrorToWatch(err, watch)
            }
    }

    private suspend fun handleManualRefresh(
        requestedListHash: UInt?,
        watch: WatchIdentifier?,
    ) {
        dispatcher.sendStatus(PebbleProtocol.STATUS_SYNCING, "Syncing...", watch)

        repository.syncNow()
            .onSuccess { fresh ->
                var latestPrefs = repository.getWatchPreferences()
                val initialVisible = repository.getWatchVisibleLists(fresh)
                val active = repository.resolveActiveList(initialVisible, requestedListHash)
                if (active != null && latestPrefs.recentListIds.isEmpty()) {
                    repository.recordListOpened(active.id)
                    latestPrefs = repository.getWatchPreferences()
                }
                val visible = repository.getWatchVisibleLists(fresh)
                dispatcher.sendListsAndPreloadedItems(
                    visibleLists = visible,
                    activeList = active,
                    listsToStream = visible,
                    includeListMeta = true,
                    showChecked = latestPrefs.showCheckedOnWatch,
                    targetWatch = watch,
                )
                recordStreamedState(visible, active, visible, includeListMeta = true, latestPrefs.showCheckedOnWatch)
            }
            .onFailure { err ->
                Log.w(TAG, "Keep manual refresh failed", err)
                sendErrorToWatch(err, watch)
            }
    }

    private suspend fun handleSilentRefresh(
        requestedListHash: UInt?,
        watch: WatchIdentifier?,
    ) {
        repository.syncNow(silent = true)
            .onSuccess { fresh ->
                val latestPrefs = repository.getWatchPreferences()
                val visible = repository.getWatchVisibleLists(fresh)
                val active = repository.resolveActiveList(visible, requestedListHash)
                val (metaChanged, changedLists) = diffAgainstCache(
                    visible,
                    active,
                    latestPrefs.showCheckedOnWatch,
                )
                if (metaChanged || changedLists.isNotEmpty()) {
                    dispatcher.sendListsAndPreloadedItems(
                        visibleLists = visible,
                        activeList = active,
                        listsToStream = changedLists,
                        includeListMeta = metaChanged,
                        showChecked = latestPrefs.showCheckedOnWatch,
                        targetWatch = watch,
                    )
                    recordStreamedState(visible, active, changedLists, metaChanged, latestPrefs.showCheckedOnWatch)
                }
            }
            .onFailure { err ->
                if (err is KeepAuthException) {
                    Log.w(TAG, "Silent sync auth expired", err)
                    sendErrorToWatch(err, watch)
                } else {
                    Log.d(TAG, "Silent Keep sync failed cleanly: ${err.message}")
                }
            }
    }

    private suspend fun diffAgainstCache(
        visibleLists: List<KeepChecklist>,
        activeList: KeepChecklist?,
        showChecked: Boolean,
    ): Pair<Boolean, List<KeepChecklist>> = stateMutex.withLock {
        val metaFp = computeMetaFingerprint(visibleLists)
        val metaChanged = metaFp != lastSentMetaFingerprint
        val changedLists = mutableListOf<KeepChecklist>()
        for (list in visibleLists) {
            val defaultCap = if (list.id == activeList?.id) {
                PebbleProtocol.MAX_ITEMS
            } else {
                WatchSyncDispatcher.MAX_PRELOAD_ITEMS_PER_LIST
            }
            val cap = if (list.id == activeList?.id) {
                PebbleProtocol.MAX_ITEMS
            } else {
                cachedListItemCaps[list.id] ?: defaultCap
            }
            val fp = computeListItemsFingerprint(list, showChecked, cap)
            if (cachedListFingerprints[list.id] != fp) {
                changedLists.add(list)
            }
        }
        metaChanged to changedLists
    }

    private suspend fun recordStreamedState(
        visibleLists: List<KeepChecklist>,
        activeList: KeepChecklist?,
        streamedLists: List<KeepChecklist>,
        includeListMeta: Boolean,
        showChecked: Boolean,
    ) = stateMutex.withLock {
        if (includeListMeta) {
            lastSentMetaFingerprint = computeMetaFingerprint(visibleLists)
        }
        for (list in streamedLists) {
            val cap = if (list.id == activeList?.id) {
                PebbleProtocol.MAX_ITEMS
            } else {
                WatchSyncDispatcher.MAX_PRELOAD_ITEMS_PER_LIST
            }
            cachedListFingerprints[list.id] = computeListItemsFingerprint(list, showChecked, cap)
            cachedListItemCaps[list.id] = cap
        }
    }

    private fun computeMetaFingerprint(visibleLists: List<KeepChecklist>): String = buildString {
        visibleLists.take(PebbleProtocol.MAX_LISTS).forEach { list ->
            append(list.id).append(':').append(list.displayTitle).append(':')
            append(list.color.protocolId).append(':').append(list.uncheckedItems.size).append(';')
        }
    }

    private fun computeListItemsFingerprint(
        list: KeepChecklist,
        showChecked: Boolean,
        maxItems: Int,
    ): String = buildString {
        append(list.id).append(':').append(list.displayTitle).append(':')
        append(list.color.protocolId).append(':')
        list.orderedForWatch(includeChecked = showChecked)
            .take(maxItems.coerceAtLeast(0))
            .forEach { item ->
                append(item.id).append('=').append(item.checked).append(':').append(item.text).append(';')
            }
    }

    private suspend fun sendErrorToWatch(err: Throwable, watch: WatchIdentifier?) {
        val status = if (err is KeepAuthException) {
            PebbleProtocol.STATUS_AUTH_REQUIRED
        } else {
            PebbleProtocol.STATUS_ERROR
        }
        dispatcher.sendStatus(
            status = status,
            message = err.message ?: "Sync error",
            targetWatch = watch,
        )
    }

    companion object {
        private const val TAG = "WatchMessageProcessor"
        private val PUNCTUATION_REGEX = Regex("\\p{P}")
        private val WHITESPACE_REGEX = Regex("\\s+")

        fun sanitizeVoiceText(raw: String): String = raw
            .replace('-', ' ')
            .replace('/', ' ')
            .replace(PUNCTUATION_REGEX, "")
            .replace(WHITESPACE_REGEX, " ")
            .trim()

        fun PebbleDictionary.getUInt(key: UInt): UInt? = when (val item = this[key]) {
            is PebbleDictionaryItem.UInt8 -> item.value.toUInt()
            is PebbleDictionaryItem.UInt16 -> item.value.toUInt()
            is PebbleDictionaryItem.UInt32 -> item.value
            is PebbleDictionaryItem.Int8 -> item.value.toUInt()
            is PebbleDictionaryItem.Int16 -> item.value.toUInt()
            is PebbleDictionaryItem.Int32 -> item.value.toUInt()
            else -> null
        }

        fun PebbleDictionary.getText(key: UInt): String? =
            (this[key] as? PebbleDictionaryItem.Text)?.value
    }
}
