package com.keepebble.core.clairvoyance

import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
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
    private val overpassEndpoints: List<String>? = null,
) {
    @Serializable
    private data class NearbySearchRequest(
        val maxResultCount: Int,
        val locationRestriction: LocationRestriction,
        val includedTypes: List<String>? = null,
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

    private class HttpStatusException(val code: Int, message: String) : IOException(message)

    suspend fun searchNearbyGoogleMaps(
        apiKey: String,
        lat: Double,
        lon: Double,
        radiusMeters: Int,
        maxResultCount: Int = 20,
        includedTypes: List<String>? = null,
    ): Result<List<ClairvoyanceProtocol.NearbyPoi>> = withContext(Dispatchers.IO) {
        try {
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
                includedTypes = includedTypes?.takeIf { it.isNotEmpty() },
            )
            val bodyJson = json.encodeToString(NearbySearchRequest.serializer(), payload)

            var lastErr: Throwable? = null
            for (attemptIdx in 0..1) {
                if (attemptIdx > 0) {
                    delay(700L)
                }
                try {
                    val req = Request.Builder()
                        .url(googleEndpoint)
                        .header("X-Goog-Api-Key", cleanKey)
                        .header(
                            "X-Goog-FieldMask",
                            "places.id,places.displayName,places.location,places.primaryType,places.types",
                        )
                        .post(bodyJson.toRequestBody(JSON_MEDIA_TYPE))
                        .build()

                    val places = httpClient.newCall(req).execute().use { res ->
                        val raw = res.body?.string().orEmpty()
                        if (!res.isSuccessful) {
                            throw HttpStatusException(res.code, "Google Places HTTP ${res.code}: ${raw.take(220)}")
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
                            val primary = dto.primaryType ?: dto.types.firstOrNull().orEmpty()
                            val cat = ClairvoyanceProtocol.classifyCategory(primary, dto.types, iconId)

                            ClairvoyanceProtocol.NearbyPoi(
                                id = dto.id.ifBlank { "${name}_${loc.latitude}_${loc.longitude}" },
                                name = name,
                                lat = loc.latitude,
                                lon = loc.longitude,
                                iconId = iconId,
                                bearingDeg = bearing,
                                distanceMeters = dist,
                                primaryType = primary,
                                category = cat,
                            )
                        }
                    }
                    return@withContext Result.success(places)
                } catch (ce: CancellationException) {
                    throw ce
                } catch (t: Throwable) {
                    lastErr = t
                    val isClientNonRetryable = (t is HttpStatusException && t.code in 400..499 && t.code != 429) ||
                        t !is IOException
                    if (isClientNonRetryable || attemptIdx == 1) {
                        throw t
                    }
                }
            }
            throw (lastErr ?: IOException("Google Places search failed"))
        } catch (ce: CancellationException) {
            throw ce
        } catch (t: Throwable) {
            Result.failure(t)
        }
    }

    suspend fun searchNearbyGoogleMapsRich(
        apiKey: String,
        lat: Double,
        lon: Double,
        radiusMeters: Int,
        maxPois: Int,
        priorityOrder: List<ClairvoyanceProtocol.PoiCategory>,
    ): Result<List<ClairvoyanceProtocol.NearbyPoi>> = coroutineScope {
        if (maxPois <= 16 && radiusMeters <= 1000) {
            return@coroutineScope searchNearbyGoogleMaps(apiKey, lat, lon, radiusMeters, maxResultCount = 20)
        }
        val topTypes = buildList {
            for (cat in priorityOrder.take(3)) {
                when (cat) {
                    ClairvoyanceProtocol.PoiCategory.FOOD -> addAll(listOf("restaurant", "fast_food_restaurant", "cafe", "bar"))
                    ClairvoyanceProtocol.PoiCategory.FUEL -> addAll(listOf("gas_station", "electric_vehicle_charging_station"))
                    ClairvoyanceProtocol.PoiCategory.STORES -> addAll(listOf("supermarket", "grocery_store", "convenience_store", "shopping_mall", "pharmacy"))
                    ClairvoyanceProtocol.PoiCategory.LODGING -> addAll(listOf("hotel", "motel"))
                    ClairvoyanceProtocol.PoiCategory.ENTERTAINMENT -> addAll(listOf("park", "movie_theater", "museum"))
                    ClairvoyanceProtocol.PoiCategory.SERVICES -> addAll(listOf("bank", "hospital", "parking"))
                    ClairvoyanceProtocol.PoiCategory.CIVIC_OTHER -> add("church")
                }
            }
        }.distinct()

        val priorityJob = async {
            searchNearbyGoogleMaps(
                apiKey = apiKey,
                lat = lat,
                lon = lon,
                radiusMeters = radiusMeters,
                maxResultCount = 20,
                includedTypes = topTypes,
            )
        }
        val generalJob = async {
            searchNearbyGoogleMaps(
                apiKey = apiKey,
                lat = lat,
                lon = lon,
                radiusMeters = radiusMeters,
                maxResultCount = 20,
                includedTypes = null,
            )
        }

        val r1 = priorityJob.await()
        val r2 = generalJob.await()
        when {
            r1.isSuccess || r2.isSuccess -> {
                val merged = (r1.getOrDefault(emptyList()) + r2.getOrDefault(emptyList()))
                    .distinctBy { it.id }
                Result.success(merged)
            }
            else -> r2
        }
    }

    suspend fun searchNearbyOsmOverpass(
        lat: Double,
        lon: Double,
        radiusMeters: Int,
        limit: Int = 20,
    ): Result<List<ClairvoyanceProtocol.NearbyPoi>> = withContext(Dispatchers.IO) {
        try {
            val r = radiusMeters.coerceIn(100, 12_000)
            val nearR = minOf(r, 800)
            val latStr = String.format(java.util.Locale.US, "%.6f", lat)
            val lonStr = String.format(java.util.Locale.US, "%.6f", lon)
            val shopClause = if (r > 2500) {
                """nwr["name"]["shop"~"^(supermarket|convenience|mall|department_store|bakery|hardware|clothes|electronics|chemist|books)$"](around:$r,$latStr,$lonStr);"""
            } else {
                """nwr["name"]["shop"](around:$r,$latStr,$lonStr);"""
            }
            val query = """
                [out:json][timeout:9];
                (
                  nwr["name"]["amenity"~"^(restaurant|fast_food|cafe|bar|pub|fuel|charging_station|pharmacy|bank|hospital|clinic|cinema|theatre|ice_cream)$"](around:$r,$latStr,$lonStr);
                  $shopClause
                  nwr["name"]["tourism"~"^(hotel|motel|museum|attraction|theme_park|viewpoint|camp_site)$"](around:$r,$latStr,$lonStr);
                  nwr["name"]["leisure"~"^(park|fitness_centre|sports_centre|stadium|bowling_alley|swimming_pool|water_park)$"](around:$r,$latStr,$lonStr);
                  nwr["name"]["amenity"~"^(place_of_worship|school|library|post_office)$"](around:$nearR,$latStr,$lonStr);
                );
                out center ${limit.coerceIn(1, 120)};
            """.trimIndent()

            val endpoints = overpassEndpoints ?: if (overpassEndpoint != OVERPASS_URL) {
                listOf(overpassEndpoint)
            } else {
                DEFAULT_OVERPASS_ENDPOINTS
            }

            val fastClient = httpClient.newBuilder()
                .connectTimeout(6, TimeUnit.SECONDS)
                .readTimeout(10, TimeUnit.SECONDS)
                .build()

            var lastFailure: Throwable? = null
            for (endpoint in endpoints) {
                for (attemptIdx in 0..1) {
                    if (attemptIdx > 0) {
                        delay(1200L)
                    }
                    try {
                        val formBody = FormBody.Builder()
                            .add("data", query)
                            .build()
                        val req = Request.Builder()
                            .url(endpoint)
                            .header("User-Agent", "RxDevPebbleCore-Clairvoyance/1.0")
                            .header("Accept", "application/json")
                            .post(formBody)
                            .build()

                        val pois = fastClient.newCall(req).execute().use { res ->
                            val raw = res.body?.string().orEmpty()
                            val trimmed = raw.trimStart()
                            if (!res.isSuccessful) {
                                throw HttpStatusException(
                                    res.code,
                                    "Overpass HTTP ${res.code} at $endpoint: ${trimmed.take(160)}",
                                )
                            }
                            if (!trimmed.startsWith("{")) {
                                throw IOException("Overpass non-JSON response at $endpoint: ${trimmed.take(160)}")
                            }
                            val root = json.parseToJsonElement(raw).jsonObject
                            val elements: JsonArray = root["elements"]?.jsonArray ?: JsonArray(emptyList())
                            elements.mapNotNull { elem ->
                                val obj = elem as? JsonObject ?: return@mapNotNull null
                                val center = obj["center"] as? JsonObject
                                val eLat = obj["lat"]?.jsonPrimitive?.doubleOrNull
                                    ?: center?.get("lat")?.jsonPrimitive?.doubleOrNull
                                    ?: return@mapNotNull null
                                val eLon = obj["lon"]?.jsonPrimitive?.doubleOrNull
                                    ?: center?.get("lon")?.jsonPrimitive?.doubleOrNull
                                    ?: return@mapNotNull null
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
                                val cat = ClairvoyanceProtocol.classifyCategory(primary, tagTypes, iconId)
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
                                    category = cat,
                                )
                            }
                        }
                        return@withContext Result.success(pois)
                    } catch (ce: CancellationException) {
                        throw ce
                    } catch (t: Throwable) {
                        lastFailure = t
                        val retrySameMirror = attemptIdx == 0 && t is HttpStatusException && t.code == 429
                        if (!retrySameMirror) {
                            break
                        }
                    }
                }
            }
            throw (lastFailure ?: IOException("All OpenStreetMap Overpass mirrors failed"))
        } catch (ce: CancellationException) {
            throw ce
        } catch (t: Throwable) {
            Result.failure(t)
        }
    }

    companion object {
        const val GOOGLE_NEARBY_URL = "https://places.googleapis.com/v1/places:searchNearby"
        const val OVERPASS_URL = "https://overpass-api.de/api/interpreter"
        val DEFAULT_OVERPASS_ENDPOINTS = listOf(
            "https://overpass.openstreetmap.fr/api/interpreter",
            "https://overpass-api.de/api/interpreter",
            "https://lz4.overpass-api.de/api/interpreter",
            "https://z.overpass-api.de/api/interpreter",
        )
        private val JSON_MEDIA_TYPE = "application/json; charset=utf-8".toMediaType()
        private val defaultJson = Json { ignoreUnknownKeys = true }

        private fun defaultHttpClient(): OkHttpClient = OkHttpClient.Builder()
            .connectTimeout(12, TimeUnit.SECONDS)
            .readTimeout(18, TimeUnit.SECONDS)
            .build()
    }
}
