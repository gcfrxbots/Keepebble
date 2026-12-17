package com.keepebble.companion.shutterbeam

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Shader
import kotlin.math.PI
import kotlin.math.sin

/**
 * Generates an animated synthetic camera feed featuring a colorful studio/outdoor scene
 * and a walking, waving person for emulator & offline testing.
 */
class DemoCameraFeedGenerator {
    private var reusableBitmap: Bitmap? = null
    private var reusableCanvas: Canvas? = null
    private var reusableWidth = 0
    private var reusableHeight = 0

    private val startMs = System.currentTimeMillis()
    @Volatile
    private var flashUntilMs = 0L
    @Volatile
    private var photoCount = 0

    fun triggerFlash(): Int {
        flashUntilMs = System.currentTimeMillis() + 260L
        photoCount += 1
        return photoCount
    }

    @Synchronized
    fun renderFrame(width: Int, height: Int): IntArray {
        var bmp = reusableBitmap
        if (bmp == null || reusableWidth != width || reusableHeight != height) {
            bmp?.recycle()
            bmp = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
            reusableBitmap = bmp
            reusableCanvas = Canvas(bmp)
            reusableWidth = width
            reusableHeight = height
        }
        val canvas = reusableCanvas!!
        val w = width.toFloat()
        val h = height.toFloat()
        val nowMs = System.currentTimeMillis()
        val tSec = (nowMs - startMs) / 1000.0

        // 1. Static sky gradient (tests dirty-tile efficiency: static sky tiles compress & skip)
        val skyPaint = Paint().apply {
            shader = LinearGradient(
                0f,
                0f,
                0f,
                h * 0.65f,
                Color.rgb(34, 102, 185),
                Color.rgb(122, 198, 240),
                Shader.TileMode.CLAMP,
            )
        }
        canvas.drawRect(0f, 0f, w, h * 0.65f, skyPaint)

        // Warm sun
        val sunPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.rgb(255, 224, 90) }
        canvas.drawCircle(w * 0.80f, h * 0.17f, w * 0.085f, sunPaint)

        // Slow drifting fluffy cloud
        val cloudX = ((tSec * 7.0) % (w + w * 0.4f)).toFloat() - w * 0.2f
        val cloudPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.rgb(245, 248, 255) }
        canvas.drawOval(RectF(cloudX, h * 0.14f, cloudX + w * 0.26f, h * 0.22f), cloudPaint)
        canvas.drawOval(RectF(cloudX + w * 0.06f, h * 0.10f, cloudX + w * 0.22f, h * 0.20f), cloudPaint)

        // Rolling green hills + studio floor
        val hillPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.rgb(52, 142, 74) }
        canvas.drawOval(RectF(-w * 0.2f, h * 0.54f, w * 0.7f, h * 0.78f), hillPaint)
        canvas.drawOval(RectF(w * 0.35f, h * 0.52f, w * 1.25f, h * 0.78f), hillPaint)

        val groundPaint = Paint().apply { color = Color.rgb(74, 166, 92) }
        canvas.drawRect(0f, h * 0.64f, w, h, groundPaint)

        // Paved foreground path
        val pathPaint = Paint().apply { color = Color.rgb(168, 162, 152) }
        canvas.drawRect(0f, h * 0.74f, w, h, pathPaint)

        // 2. Animated person walking smoothly side-to-side and waving
        val walkCycle = sin(tSec * 1.3).toFloat()
        val px = w * (0.50f + 0.26f * walkCycle)
        val groundY = h * 0.79f
        val bob = kotlin.math.abs(sin(tSec * 5.2)).toFloat() * (h * 0.02f)
        val scale = h / 114f

        val shadowPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(110, 20, 20, 20) }
        canvas.drawOval(RectF(px - 11f * scale, groundY - 2f * scale, px + 11f * scale, groundY + 4f * scale), shadowPaint)

        val legSwing = sin(tSec * 5.2).toFloat() * 7f * scale
        val pantsPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.rgb(34, 46, 78)
            strokeWidth = 4.5f * scale
            strokeCap = Paint.Cap.ROUND
        }
        val hipY = groundY - 19f * scale - bob
        canvas.drawLine(px - 3f * scale, hipY, px - 3f * scale + legSwing, groundY - bob, pantsPaint)
        canvas.drawLine(px + 3f * scale, hipY, px + 3f * scale - legSwing, groundY - bob, pantsPaint)

        // Torso (RX Crimson Jacket)
        val jacketPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.rgb(178, 42, 42) }
        val torsoTop = hipY - 18f * scale
        canvas.drawRoundRect(
            RectF(px - 8f * scale, torsoTop, px + 8f * scale, hipY + 2f * scale),
            3f * scale,
            3f * scale,
            jacketPaint,
        )

        // Waving arm + swinging arm
        val armPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.rgb(214, 72, 72)
            strokeWidth = 3.8f * scale
            strokeCap = Paint.Cap.ROUND
        }
        val wave = sin(tSec * 6.5 + PI / 4).toFloat() * 6f * scale
        canvas.drawLine(px - 8f * scale, torsoTop + 3f * scale, px - 13f * scale, torsoTop + 12f * scale - legSwing * 0.5f, armPaint)
        canvas.drawLine(px + 8f * scale, torsoTop + 3f * scale, px + 16f * scale, torsoTop - 7f * scale + wave, armPaint)

        // Head
        val skinPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.rgb(245, 200, 165) }
        val headCy = torsoTop - 8f * scale
        canvas.drawCircle(px, headCy, 7.5f * scale, skinPaint)

        // Hair cap
        val hairPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.rgb(42, 30, 24) }
        canvas.drawArc(
            RectF(px - 7.8f * scale, headCy - 8.2f * scale, px + 7.8f * scale, headCy + 6f * scale),
            180f,
            180f,
            true,
            hairPaint,
        )

        // 3. Subtle viewfinder corner brackets + LIVE pill
        val cornerPaint = Paint().apply {
            color = Color.WHITE
            strokeWidth = 1.6f * scale
            style = Paint.Style.STROKE
        }
        val pad = 5f * scale
        val len = 9f * scale
        canvas.drawLine(pad, pad, pad + len, pad, cornerPaint)
        canvas.drawLine(pad, pad, pad, pad + len, cornerPaint)
        canvas.drawLine(w - pad, pad, w - pad - len, pad, cornerPaint)
        canvas.drawLine(w - pad, pad, w - pad, pad + len, cornerPaint)
        canvas.drawLine(pad, h - pad, pad + len, h - pad, cornerPaint)
        canvas.drawLine(pad, h - pad, pad, h - pad - len, cornerPaint)
        canvas.drawLine(w - pad, h - pad, w - pad - len, h - pad, cornerPaint)
        canvas.drawLine(w - pad, h - pad, w - pad, h - pad - len, cornerPaint)

        val labelPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.WHITE
            textSize = 7.5f * scale
            isFakeBoldText = true
        }
        val recDotPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = if ((nowMs / 500) % 2 == 0L) Color.rgb(220, 45, 45) else Color.rgb(120, 25, 25)
        }
        canvas.drawCircle(pad + 5f * scale, pad + 7f * scale, 2.5f * scale, recDotPaint)
        canvas.drawText(
            if (photoCount > 0) "DEMO #$photoCount" else "DEMO LIVE",
            pad + 10f * scale,
            pad + 9.5f * scale,
            labelPaint,
        )

        // Crisp white shutter flash effect when photo snapped
        if (nowMs < flashUntilMs) {
            val flashAlpha = (((flashUntilMs - nowMs).toFloat() / 260f) * 210f).toInt().coerceIn(0, 210)
            canvas.drawColor(Color.argb(flashAlpha, 255, 255, 255))
        }

        val pixels = IntArray(width * height)
        bmp.getPixels(pixels, 0, width, 0, 0, width, height)
        return pixels
    }
}
