package com.keepebble.core.clairvoyance

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.contentOrNull
import kotlinx.serialization.json.doubleOrNull
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import okhttp3.FormBody
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import java.io.IOException
import java.util.concurrent.TimeUnit
import kotlin.math.roundToInt

/**
 * Queries Google Places API (New) `places:searchNearby` (or an optional free
 * OpenStreetMap Overpass fallback when no Google API key is configured) and
 * returns named POIs with precomputed distance, bearing, and Skyrim icon IDs.
 */
class GooglePlacesClient(
    private val httpClient: OkHttpClient = defaultHttpClient(),
    private val googleEndpoint: String = GOOGLE_NEARBY_URL,
    private val overpassEndpoint: String = OVERPASS_URL,
    private val json: Json = defaultJson,
) {
    @Serializable
    private data class NearbySearchRequest(
        val maxResultCount: Int,
        val locationRestriction: LocationRestriction,
    )

    @Serializable
    private data class LocationRestriction(
        val circle: CircleRegion,
    )

    @Serializable
    private data class CircleRegion(
        val center: LatLngLiteral,
        val radius: Double,
    )

    @Serializable
    private data class LatLngLiteral(
        val latitude: Double,
        val longitude: Double,
    )

    @Serializable
    private data class NearbySearchResponse(
        val places: List<GooglePlaceDto> = emptyList(),
    )

    @Serializable
    private data class GooglePlaceDto(
        val id: String = "",
        val displayName: LocalizedText? = null,
        val location: LatLngLiteral? = null,
        val primaryType: String? = null,
        val types: List<String> = emptyList(),
    )

    @Serializable
    private data class LocalizedText(
        val text: String = "",
        @SerialName("languageCode")
        val languageCode: String? = null,
    )

    suspend fun searchNearbyGoogleMaps(
        apiKey: String,
        lat: Double,
        lon: Double,
        radiusMeters: Int,
        maxResultCount: Int = 20,
    ): Result<List<ClairvoyanceProtocol.NearbyPoi>> = withContext(Dispatchers.IO) {
        runCatching {
            val cleanKey = apiKey.trim()
            require(cleanKey.isNotEmpty()) { "Google Maps API key is required" }

            val clampedRadius = radiusMeters.coerceIn(50, 50_000).toDouble()
            val payload = NearbySearchRequest(
                maxResultCount = maxResultCount.coerceIn(1, 20),
                locationRestriction = LocationRestriction(
                    circle = CircleRegion(
                        center = LatLngLiteral(latitude = lat, longitude = lon),
                        radius = clampedRadius,
                    ),
                ),
            )
            val bodyJson = json.encodeToString(NearbySearchRequest.serializer(), payload)
            val req = Request.Builder()
                .url(googleEndpoint)
                .header("X-Goog-Api-Key", cleanKey)
                .header(
                    "X-Goog-FieldMask",
                    "places.id,places.displayName,places.location,places.primaryType,places.types",
                )
                .post(bodyJson.toRequestBody(JSON_MEDIA_TYPE))
                .build()

            httpClient.newCall(req).execute().use { res ->
                val raw = res.body?.string().orEmpty()
                if (!res.isSuccessful) {
                    throw IOException("Google Places HTTP ${res.code}: ${raw.take(220)}")
                }
                val parsed = json.decodeFromString(NearbySearchResponse.serializer(), raw)
                parsed.places.mapNotNull { dto ->
                    val name = dto.displayName?.text?.trim().orEmpty()
                    val loc = dto.location ?: return@mapNotNull null
                    if (name.isEmpty()) return@mapNotNull null

                    val dist = ClairvoyanceProtocol.haversineMeters(lat, lon, loc.latitude, loc.longitude)
                        .roundToInt()
                        .coerceIn(0, 65535)
                    val bearing = ClairvoyanceProtocol.initialBearingDeg(lat, lon, loc.latitude, loc.longitude)
                        .roundToInt()
                        .mod(360)
                    val iconId = ClairvoyanceProtocol.mapGooglePlaceTypeToIconId(dto.primaryType, dto.types)

                    ClairvoyanceProtocol.NearbyPoi(
                        id = dto.id.ifBlank { "${name}_${loc.latitude}_${loc.longitude}" },
                        name = name,
                        lat = loc.latitude,
                        lon = loc.longitude,
                        iconId = iconId,
                        bearingDeg = bearing,
                        distanceMeters = dist,
                        primaryType = dto.primaryType ?: dto.types.firstOrNull().orEmpty(),
                    )
                }
            }
        }
    }

    suspend fun searchNearbyOsmOverpass(
        lat: Double,
        lon: Double,
        radiusMeters: Int,
        limit: Int = 20,
    ): Result<List<ClairvoyanceProtocol.NearbyPoi>> = withContext(Dispatchers.IO) {
        runCatching {
            val r = radiusMeters.coerceIn(100, 12_000)
            val query = """
                [out:json][timeout:12];
                (
                  node["name"]["amenity"](around:$r,$lat,$lon);
                  node["name"]["shop"](around:$r,$lat,$lon);
                  node["name"]["tourism"](around:$r,$lat,$lon);
                  node["name"]["leisure"](around:$r,$lat,$lon);
                );
                out body ${limit.coerceIn(1, 40)};
            """.trimIndent()

            val formBody = FormBody.Builder()
                .add("data", query)
                .build()
            val req = Request.Builder()
                .url(overpassEndpoint)
                .header("User-Agent", "RxDevPebbleCore-Clairvoyance/1.0")
                .post(formBody)
                .build()

            httpClient.newCall(req).execute().use { res ->
                val raw = res.body?.string().orEmpty()
                if (!res.isSuccessful) {
                    throw IOException("Overpass HTTP ${res.code}: ${raw.take(200)}")
                }
                val root = json.parseToJsonElement(raw).jsonObject
                val elements: JsonArray = root["elements"]?.jsonArray ?: JsonArray(emptyList())
                elements.mapNotNull { elem ->
                    val obj = elem as? JsonObject ?: return@mapNotNull null
                    val eLat = obj["lat"]?.jsonPrimitive?.doubleOrNull ?: return@mapNotNull null
                    val eLon = obj["lon"]?.jsonPrimitive?.doubleOrNull ?: return@mapNotNull null
                    val tags = obj["tags"] as? JsonObject ?: return@mapNotNull null
                    val name = tags["name"]?.jsonPrimitive?.contentOrNull?.trim().orEmpty()
                    if (name.isEmpty()) return@mapNotNull null

                    val tagTypes = listOfNotNull(
                        tags["amenity"]?.jsonPrimitive?.contentOrNull,
                        tags["shop"]?.jsonPrimitive?.contentOrNull,
                        tags["tourism"]?.jsonPrimitive?.contentOrNull,
                        tags["leisure"]?.jsonPrimitive?.contentOrNull,
                    )
                    val primary = tagTypes.firstOrNull().orEmpty()
                    val dist = ClairvoyanceProtocol.haversineMeters(lat, lon, eLat, eLon)
                        .roundToInt()
                        .coerceIn(0, 65535)
                    val bearing = ClairvoyanceProtocol.initialBearingDeg(lat, lon, eLat, eLon)
                        .roundToInt()
                        .mod(360)
                    val iconId = ClairvoyanceProtocol.mapGooglePlaceTypeToIconId(primary, tagTypes)
                    val idStr = obj["id"]?.jsonPrimitive?.contentOrNull ?: "${name}_${eLat}_${eLon}"

                    ClairvoyanceProtocol.NearbyPoi(
                        id = "osm_$idStr",
                        name = name,
                        lat = eLat,
                        lon = eLon,
                        iconId = iconId,
                        bearingDeg = bearing,
                        distanceMeters = dist,
                        primaryType = primary,
                    )
                }
            }
        }
    }

    companion object {
        const val GOOGLE_NEARBY_URL = "https://places.googleapis.com/v1/places:searchNearby"
        const val OVERPASS_URL = "https://overpass-api.de/api/interpreter"
        private val JSON_MEDIA_TYPE = "application/json; charset=utf-8".toMediaType()
        private val defaultJson = Json { ignoreUnknownKeys = true }

        private fun defaultHttpClient(): OkHttpClient = OkHttpClient.Builder()
            .connectTimeout(12, TimeUnit.SECONDS)
            .readTimeout(18, TimeUnit.SECONDS)
            .build()
    }
}
