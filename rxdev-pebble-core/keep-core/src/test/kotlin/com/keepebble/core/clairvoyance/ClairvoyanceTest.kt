package com.keepebble.core.clairvoyance

import kotlinx.coroutines.test.runTest
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import org.junit.jupiter.api.Assertions.assertEquals
import org.junit.jupiter.api.Assertions.assertTrue
import org.junit.jupiter.api.Test
import kotlin.random.Random

class ClairvoyanceTest {

    @Test
    fun `haversine and bearing calculate accurate cardinal directions and distances`() {
        // Point roughly ~111m North
        val distN = ClairvoyanceProtocol.haversineMeters(40.0, -75.0, 40.001, -75.0)
        val brgN = ClairvoyanceProtocol.initialBearingDeg(40.0, -75.0, 40.001, -75.0)
        assertTrue(distN in 105.0..118.0)
        assertTrue(brgN < 1.0 || brgN > 359.0)

        // Point due East
        val brgE = ClairvoyanceProtocol.initialBearingDeg(40.0, -75.0, 40.0, -74.999)
        assertTrue(brgE in 89.0..91.0)

        // Point due South
        val brgS = ClairvoyanceProtocol.initialBearingDeg(40.0, -75.0, 39.999, -75.0)
        assertTrue(brgS in 179.0..181.0)

        // Point due West
        val brgW = ClairvoyanceProtocol.initialBearingDeg(40.0, -75.0, 40.0, -75.001)
        assertTrue(brgW in 269.0..271.0)
    }

    @Test
    fun `formatDistanceImperial switches from feet to miles at one quarter mile`() {
        assertEquals("100 ft", ClairvoyanceProtocol.formatDistanceImperial(30))
        assertEquals("1150 ft", ClairvoyanceProtocol.formatDistanceImperial(350))
        // >= 402 meters (~1/4 mile) formats in miles
        assertEquals("0.3 mi", ClairvoyanceProtocol.formatDistanceImperial(420))
        assertEquals("1.0 mi", ClairvoyanceProtocol.formatDistanceImperial(1609))
    }

    @Test
    fun `speed tiers scale range cleanly from foot to highway`() {
        assertEquals(ClairvoyanceProtocol.SpeedTier.FOOT, ClairvoyanceProtocol.SpeedTier.fromSpeedMetersPerSec(1.2f))
        assertEquals(500, ClairvoyanceProtocol.SpeedTier.FOOT.radiusMeters)
        assertEquals(ClairvoyanceProtocol.SpeedTier.BIKE, ClairvoyanceProtocol.SpeedTier.fromSpeedMetersPerSec(5.5f))
        assertEquals(ClairvoyanceProtocol.SpeedTier.CAR, ClairvoyanceProtocol.SpeedTier.fromSpeedMetersPerSec(15.0f))
        assertEquals(4800, ClairvoyanceProtocol.SpeedTier.CAR.radiusMeters)
        assertEquals(ClairvoyanceProtocol.SpeedTier.HIGHWAY, ClairvoyanceProtocol.SpeedTier.fromSpeedMetersPerSec(28.0f))
        assertEquals(12000, ClairvoyanceProtocol.SpeedTier.HIGHWAY.radiusMeters)
    }

    @Test
    fun `google place types map accurately to 64-icon skyrim atlas indices`() {
        assertEquals(2, ClairvoyanceProtocol.mapGooglePlaceTypeToIconId("restaurant"))
        assertEquals(6, ClairvoyanceProtocol.mapGooglePlaceTypeToIconId("coffee_shop"))
        assertEquals(27, ClairvoyanceProtocol.mapGooglePlaceTypeToIconId("hotel"))
        assertEquals(30, ClairvoyanceProtocol.mapGooglePlaceTypeToIconId("gas_station"))
        assertEquals(32, ClairvoyanceProtocol.mapGooglePlaceTypeToIconId("hospital"))
        assertEquals(40, ClairvoyanceProtocol.mapGooglePlaceTypeToIconId("pizza_restaurant"))
        assertEquals(43, ClairvoyanceProtocol.mapGooglePlaceTypeToIconId("bank"))
        assertEquals(63, ClairvoyanceProtocol.mapGooglePlaceTypeToIconId("historical_landmark"))
        assertEquals(0, ClairvoyanceProtocol.mapGooglePlaceTypeToIconId("unknown_xyz"))
    }

    @Test
    fun `selectRandomPois caps count without duplicates and binary batch round-trips`() {
        val all = (0 until 20).map { idx ->
            ClairvoyanceProtocol.NearbyPoi(
                id = "poi_$idx",
                name = "Tavern #$idx LongNameTrimmedCheck",
                lat = 40.0 + idx * 0.001,
                lon = -75.0,
                iconId = idx % 64,
                bearingDeg = (idx * 18) % 360,
                distanceMeters = 80 + idx * 45,
                primaryType = "restaurant",
            )
        }
        val picked = ClairvoyanceProtocol.selectRandomPois(all, maxPois = 8, random = Random(42))
        assertEquals(8, picked.size)
        assertEquals(8, picked.map { it.id }.toSet().size)

        val packed = ClairvoyanceProtocol.packPoiBatch(picked)
        assertTrue(packed.size <= ClairvoyanceProtocol.MAX_BATCH_BYTES)
        val unpacked = ClairvoyanceProtocol.unpackPoiBatch(packed)
        assertEquals(picked.size, unpacked.size)
        for (i in picked.indices) {
            assertEquals(picked[i].bearingDeg, unpacked[i].bearingDeg)
            assertEquals(picked[i].distanceMeters, unpacked[i].distanceMeters)
            assertEquals(picked[i].iconId, unpacked[i].iconId)
            assertTrue(picked[i].name.startsWith(unpacked[i].name))
            assertTrue(unpacked[i].name.toByteArray(Charsets.UTF_8).size <= ClairvoyanceProtocol.MAX_POI_NAME_BYTES)
        }
    }

    @Test
    fun `searchNearbyGoogleMaps and searchNearbyOsmOverpass parse places cleanly`() = runTest {
        val server = MockWebServer()
        server.start()
        try {
            val googleJson = """
                {
                  "places": [
                    {
                      "id": "g1",
                      "displayName": {"text": "The Bannered Mare", "languageCode": "en"},
                      "location": {"latitude": 40.001, "longitude": -75.0},
                      "primaryType": "hotel",
                      "types": ["hotel", "lodging"]
                    },
                    {
                      "id": "g2",
                      "displayName": {"text": "Winking Skeever", "languageCode": "en"},
                      "location": {"latitude": 40.0, "longitude": -74.998},
                      "primaryType": "restaurant",
                      "types": ["restaurant", "bar"]
                    }
                  ]
                }
            """.trimIndent()

            val osmJson = """
                {
                  "elements": [
                    {
                      "type": "node",
                      "id": 999,
                      "lat": 39.999,
                      "lon": -75.0,
                      "tags": {"name": "Arcadia's Cauldron", "amenity": "pharmacy"}
                    }
                  ]
                }
            """.trimIndent()

            server.enqueue(MockResponse().setResponseCode(200).setBody(googleJson))
            server.enqueue(MockResponse().setResponseCode(200).setBody(osmJson))

            val client = GooglePlacesClient(
                googleEndpoint = server.url("/v1/places:searchNearby").toString(),
                overpassEndpoint = server.url("/api/interpreter").toString(),
            )

            val gRes = client.searchNearbyGoogleMaps("test_key_123", 40.0, -75.0, 500)
            assertTrue(gRes.isSuccess)
            val gPlaces = gRes.getOrThrow()
            assertEquals(2, gPlaces.size)
            assertEquals("The Bannered Mare", gPlaces[0].name)
            assertEquals(27, gPlaces[0].iconId)
            assertEquals(2, gPlaces[1].iconId)

            val recordedGoogleReq = server.takeRequest()
            assertEquals("test_key_123", recordedGoogleReq.getHeader("X-Goog-Api-Key"))
            assertTrue(recordedGoogleReq.getHeader("X-Goog-FieldMask").orEmpty().contains("places.primaryType"))

            val oRes = client.searchNearbyOsmOverpass(40.0, -75.0, 500)
            assertTrue(oRes.isSuccess)
            val oPlaces = oRes.getOrThrow()
            assertEquals(1, oPlaces.size)
            assertEquals("Arcadia's Cauldron", oPlaces[0].name)
            assertEquals(38, oPlaces[0].iconId)
        } finally {
            server.shutdown()
        }
    }

    @Test
    fun `searchNearbyOsmOverpass fails over past 502 and html responses and parses way centers`() = runTest {
        val badMirror = MockWebServer()
        val goodMirror = MockWebServer()
        badMirror.start()
        goodMirror.start()
        try {
            badMirror.enqueue(MockResponse().setResponseCode(502).setBody("Bad Gateway"))
            badMirror.enqueue(MockResponse().setResponseCode(200).setBody("<html><body>Too busy</body></html>"))

            val wayJson = """
                {
                  "elements": [
                    {
                      "type": "way",
                      "id": 4242,
                      "center": {"lat": 40.002, "lon": -75.0},
                      "tags": {"name": "Candlehearth Hall", "tourism": "hotel"}
                    }
                  ]
                }
            """.trimIndent()
            goodMirror.enqueue(MockResponse().setResponseCode(200).setBody(wayJson))

            val client = GooglePlacesClient(
                overpassEndpoints = listOf(
                    badMirror.url("/api/interpreter").toString(),
                    goodMirror.url("/api/interpreter").toString(),
                ),
            )

            val res1 = client.searchNearbyOsmOverpass(40.0, -75.0, 600)
            assertTrue(res1.isSuccess)
            val places1 = res1.getOrThrow()
            assertEquals(1, places1.size)
            assertEquals("Candlehearth Hall", places1[0].name)
            assertEquals(27, places1[0].iconId)

            // Also verify HTML-with-200 fails over cleanly to Mirror 2
            goodMirror.enqueue(MockResponse().setResponseCode(200).setBody(wayJson))
            val res2 = client.searchNearbyOsmOverpass(40.0, -75.0, 600)
            assertTrue(res2.isSuccess)
            assertEquals("Candlehearth Hall", res2.getOrThrow().first().name)
        } finally {
            badMirror.shutdown()
            goodMirror.shutdown()
        }
    }
}
