package com.keepebble.core.protocol

import java.util.UUID

/**
 * Shared AppMessage protocol definitions matching docs/protocol.md and pebble-app/src/c/protocol.h.
 */
object PebbleProtocol {
    val WATCHAPP_UUID: UUID = UUID.fromString("8c4a2e10-7b3d-4f6a-9c5e-1d8a3f7b2e01")

    // AppMessage Keys (uint32)
    const val KEY_MSG_TYPE: UInt = 1u
    const val KEY_LIST_INDEX: UInt = 2u
    const val KEY_LIST_COUNT: UInt = 3u
    const val KEY_ITEM_INDEX: UInt = 4u
    const val KEY_ITEM_COUNT: UInt = 5u
    const val KEY_ITEM_HASH: UInt = 6u
    const val KEY_CHECKED: UInt = 7u
    const val KEY_COLOR_ID: UInt = 8u
    const val KEY_UNCHECKED_COUNT: UInt = 9u
    const val KEY_TEXT: UInt = 10u
    const val KEY_STATUS: UInt = 11u
    const val KEY_SEQ: UInt = 12u
    const val KEY_LIST_HASH: UInt = 13u
    const val KEY_SYNC_INTERVAL: UInt = 14u
    const val KEY_KITTY_ODDS: UInt = 15u
    const val DEFAULT_SYNC_INTERVAL_SEC: Int = 15
    const val DEFAULT_KITTY_CHANCE_BPS: Int = 200

    // Watch -> Phone opcodes
    const val MSG_W2P_INIT: UByte = 1u
    const val MSG_W2P_SELECT_LIST: UByte = 2u
    const val MSG_W2P_TOGGLE_ITEM: UByte = 3u
    const val MSG_W2P_ADD_ITEM: UByte = 4u
    const val MSG_W2P_REFRESH: UByte = 5u
    const val MSG_W2P_SILENT_REFRESH: UByte = 6u

    // Phone -> Watch opcodes
    const val MSG_P2W_LIST_META: UByte = 10u
    const val MSG_P2W_LIST_BEGIN: UByte = 11u
    const val MSG_P2W_ITEM_DATA: UByte = 12u
    const val MSG_P2W_SYNC_STATUS: UByte = 13u

    // Sync status codes
    const val STATUS_OK: UByte = 0u
    const val STATUS_SYNCING: UByte = 1u
    const val STATUS_AUTH_REQUIRED: UByte = 2u
    const val STATUS_ERROR: UByte = 3u

    // Watch sizing constraints
    const val MAX_LISTS = 12
    const val MAX_ITEMS = 48
    const val MAX_TITLE_BYTES = 36
    const val MAX_TEXT_BYTES = 80

    /**
     * Stable 32-bit FNV-1a hash over UTF-8 bytes of a Keep node ID.
     */
    fun fnv1a32(value: String): UInt {
        var hash = 0x811c9dc5u
        val bytes = value.toByteArray(Charsets.UTF_8)
        for (b in bytes) {
            hash = hash xor (b.toUInt() and 0xffu)
            hash *= 0x01000193u
        }
        return hash
    }

    /**
     * Truncates a string to fit within maxBytes of UTF-8 without splitting multi-byte characters.
     */
    fun truncateUtf8(input: String, maxBytes: Int): String {
        val cleaned = input.replace('\n', ' ').replace('\r', ' ').trim()
        val encoded = cleaned.toByteArray(Charsets.UTF_8)
        if (encoded.size <= maxBytes) return cleaned
        if (maxBytes <= 3) return "..."

        val target = maxBytes - 3
        val sb = StringBuilder()
        var used = 0
        var i = 0
        while (i < cleaned.length) {
            val cp = cleaned.codePointAt(i)
            val charStr = String(Character.toChars(cp))
            val byteLen = charStr.toByteArray(Charsets.UTF_8).size
            if (used + byteLen > target) break
            sb.append(charStr)
            used += byteLen
            i += Character.charCount(cp)
        }
        return sb.toString().trimEnd() + "..."
    }
}
