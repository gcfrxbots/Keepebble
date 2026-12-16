package com.keepebble.core.protocol

import org.junit.jupiter.api.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class PebbleProtocolTest {
    @Test
    fun `fnv1a32 matches reference test vectors`() {
        assertEquals(0x811c9dc5u, PebbleProtocol.fnv1a32(""))
        assertEquals(0xe40c292cu, PebbleProtocol.fnv1a32("a"))
        assertEquals(0xbf9cf968u, PebbleProtocol.fnv1a32("foobar"))
    }

    @Test
    fun `truncateUtf8 keeps valid UTF-8 and respects byte budget`() {
        val longAscii = "Organic extra virgin olive oil from California grocery store"
        val truncated = PebbleProtocol.truncateUtf8(longAscii, 20)
        assertTrue(truncated.toByteArray(Charsets.UTF_8).size <= 20)
        assertTrue(truncated.endsWith("..."))

        val emojiText = "Avocados 🥑🥑🥑🥑🥑🥑"
        val truncatedEmoji = PebbleProtocol.truncateUtf8(emojiText, 16)
        assertTrue(truncatedEmoji.toByteArray(Charsets.UTF_8).size <= 16)
        // Round-tripping UTF-8 must not produce replacement chars
        val roundTripped = String(truncatedEmoji.toByteArray(Charsets.UTF_8), Charsets.UTF_8)
        assertEquals(truncatedEmoji, roundTripped)
    }
}
