package com.keepebble.companion.shutterbeam

import android.app.Activity
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.PixelFormat
import android.graphics.Rect
import android.hardware.display.DisplayManager
import android.hardware.display.VirtualDisplay
import android.media.ImageReader
import android.media.projection.MediaProjection
import android.media.projection.MediaProjectionManager
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.util.Log
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import androidx.core.content.ContextCompat
import com.keepebble.companion.ui.MainActivity
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow

/**
 * Optional High-FPS capture backend using a GPU-scaled VirtualDisplay + MediaProjection.
 */
class ShutterbeamMediaProjectionService : Service() {
    private val mainHandler = Handler(Looper.getMainLooper())
    private var mediaProjection: MediaProjection? = null
    private var virtualDisplay: VirtualDisplay? = null
    private var imageReader: ImageReader? = null
    private var rowBitmap: Bitmap? = null
    private var scaledBitmap: Bitmap? = null
    private var scaledCanvas: Canvas? = null
    private var reusablePixels: IntArray? = null
    private var lastCachedCropKey: String = ""
    private var scaledWidth = 0
    private var scaledHeight = 0

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        ensureNotificationChannel()
        val notification = buildNotification()
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                ServiceCompat.startForeground(
                    this,
                    NOTIFICATION_ID,
                    notification,
                    ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION,
                )
            } else {
                startForeground(NOTIFICATION_ID, notification)
            }
        } catch (t: Throwable) {
            Log.w(TAG, "Failed to start MediaProjection FGS", t)
            stopSelf()
            return START_NOT_STICKY
        }

        when (intent?.action) {
            ACTION_STOP -> {
                stopCaptureInternal()
                ServiceCompat.stopForeground(this, ServiceCompat.STOP_FOREGROUND_REMOVE)
                stopSelf()
                return START_NOT_STICKY
            }
            ACTION_START -> {
                val resultCode = intent.getIntExtra(EXTRA_RESULT_CODE, Activity.RESULT_CANCELED)
                val data: Intent? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                    intent.getParcelableExtra(EXTRA_RESULT_DATA, Intent::class.java)
                } else {
                    @Suppress("DEPRECATION")
                    intent.getParcelableExtra(EXTRA_RESULT_DATA)
                }
                if (resultCode == Activity.RESULT_OK && data != null) {
                    startProjection(resultCode, data)
                } else {
                    stopCaptureInternal()
                    stopSelf()
                }
            }
        }
        return START_NOT_STICKY
    }

    private fun startProjection(resultCode: Int, data: Intent) {
        stopCaptureInternal()
        val mpm = getSystemService(MediaProjectionManager::class.java) ?: return
        val projection = mpm.getMediaProjection(resultCode, data) ?: return
        projection.registerCallback(
            object : MediaProjection.Callback() {
                override fun onStop() {
                    stopCaptureInternal()
                    stopSelf()
                }
            },
            mainHandler,
        )

        val metrics = resources.displayMetrics
        val captureW = 240
        val aspect = metrics.heightPixels.toFloat() / metrics.widthPixels.toFloat().coerceAtLeast(1f)
        val captureH = (captureW * aspect).toInt().coerceIn(240, 560)

        val reader = ImageReader.newInstance(captureW, captureH, PixelFormat.RGBA_8888, 2)
        val vDisplay = projection.createVirtualDisplay(
            "ShutterbeamViewfinder",
            captureW,
            captureH,
            metrics.densityDpi,
            DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR,
            reader.surface,
            null,
            mainHandler,
        )

        mediaProjection = projection
        imageReader = reader
        virtualDisplay = vDisplay
        instance = this
        _isRunning.value = true
    }

    @Synchronized
    fun captureLatestPixels(
        targetWidth: Int,
        targetHeight: Int,
        cropTopFrac: Float,
        cropBottomFrac: Float,
    ): IntArray? {
        val reader = imageReader ?: return null
        val cropKey = "$targetWidth:$targetHeight:$cropTopFrac:$cropBottomFrac"
        val image = reader.acquireLatestImage()
        if (image == null) {
            return if (lastCachedCropKey == cropKey) reusablePixels else null
        }
        return try {
            val plane = image.planes[0]
            val buffer = plane.buffer
            val pixelStride = plane.pixelStride
            val rowStride = plane.rowStride
            val rowPadding = rowStride - pixelStride * image.width
            val rawW = image.width + rowPadding / pixelStride
            val rawH = image.height

            var rb = rowBitmap
            if (rb == null || rb.width != rawW || rb.height != rawH) {
                rb?.recycle()
                rb = Bitmap.createBitmap(rawW, rawH, Bitmap.Config.ARGB_8888)
                rowBitmap = rb
            }
            buffer.rewind()
            rb.copyPixelsFromBuffer(buffer)

            var outBmp = scaledBitmap
            if (outBmp == null || scaledWidth != targetWidth || scaledHeight != targetHeight) {
                outBmp?.recycle()
                outBmp = Bitmap.createBitmap(targetWidth, targetHeight, Bitmap.Config.ARGB_8888)
                scaledBitmap = outBmp
                scaledCanvas = Canvas(outBmp)
                scaledWidth = targetWidth
                scaledHeight = targetHeight
            }

            val topPx = (image.height * cropTopFrac).toInt().coerceIn(0, image.height - 16)
            val botPx = (image.height * cropBottomFrac).toInt().coerceIn(topPx + 16, image.height)
            val cropH = (botPx - topPx).coerceAtLeast(1)
            val targetAspect = targetWidth.toFloat() / targetHeight.toFloat()
            val desiredW = (cropH * targetAspect).toInt().coerceIn(16, image.width)
            val leftPx = ((image.width - desiredW) / 2).coerceAtLeast(0)

            val srcRect = Rect(leftPx, topPx, (leftPx + desiredW).coerceAtMost(image.width), botPx)
            val dstRect = Rect(0, 0, targetWidth, targetHeight)
            scaledCanvas?.drawBitmap(rb, srcRect, dstRect, SMOOTH_PAINT)

            val needed = targetWidth * targetHeight
            var out = reusablePixels
            if (out == null || out.size != needed) {
                out = IntArray(needed)
                reusablePixels = out
            }
            outBmp.getPixels(out, 0, targetWidth, 0, 0, targetWidth, targetHeight)
            lastCachedCropKey = cropKey
            out
        } catch (t: Throwable) {
            Log.w(TAG, "Failed reading VirtualDisplay frame", t)
            null
        } finally {
            image.close()
        }
    }

    private fun stopCaptureInternal() {
        _isRunning.value = false
        if (instance === this) {
            instance = null
        }
        runCatching { virtualDisplay?.release() }
        virtualDisplay = null
        runCatching { imageReader?.close() }
        imageReader = null
        runCatching { mediaProjection?.stop() }
        mediaProjection = null
        rowBitmap?.recycle()
        rowBitmap = null
        scaledBitmap?.recycle()
        scaledBitmap = null
        scaledCanvas = null
        reusablePixels = null
        lastCachedCropKey = ""
    }

    override fun onDestroy() {
        stopCaptureInternal()
        super.onDestroy()
    }

    private fun ensureNotificationChannel() {
        val nm = getSystemService(NotificationManager::class.java) ?: return
        if (nm.getNotificationChannel(CHANNEL_ID) == null) {
            val ch = NotificationChannel(
                CHANNEL_ID,
                "Shutterbeam Live Capture",
                NotificationManager.IMPORTANCE_LOW,
            )
            nm.createNotificationChannel(ch)
        }
    }

    private fun buildNotification(): Notification {
        val openIntent = PendingIntent.getActivity(
            this,
            0,
            Intent(this, MainActivity::class.java).apply {
                flags = Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_CLEAR_TOP
            },
            PendingIntent.FLAG_IMMUTABLE,
        )
        return NotificationCompat.Builder(this, CHANNEL_ID)
            .setSmallIcon(android.R.drawable.ic_menu_camera)
            .setContentTitle("Shutterbeam High-FPS Active")
            .setContentText("Streaming live camera viewfinder to Pebble Time 2")
            .setContentIntent(openIntent)
            .setOngoing(true)
            .setSilent(true)
            .build()
    }

    companion object {
        private const val TAG = "ShutterbeamProjection"
        private const val CHANNEL_ID = "shutterbeam_projection_channel"
        private const val NOTIFICATION_ID = 4190
        private val SMOOTH_PAINT = Paint(Paint.FILTER_BITMAP_FLAG)

        const val ACTION_START = "com.keepebble.companion.shutterbeam.START"
        const val ACTION_STOP = "com.keepebble.companion.shutterbeam.STOP"
        const val EXTRA_RESULT_CODE = "result_code"
        const val EXTRA_RESULT_DATA = "result_data"

        @Volatile
        var instance: ShutterbeamMediaProjectionService? = null
            private set

        private val _isRunning = MutableStateFlow(false)
        val isRunning: StateFlow<Boolean> = _isRunning.asStateFlow()

        fun start(context: Context, resultCode: Int, data: Intent) {
            val intent = Intent(context, ShutterbeamMediaProjectionService::class.java).apply {
                action = ACTION_START
                putExtra(EXTRA_RESULT_CODE, resultCode)
                putExtra(EXTRA_RESULT_DATA, data)
            }
            ContextCompat.startForegroundService(context, intent)
        }

        fun stop(context: Context) {
            val intent = Intent(context, ShutterbeamMediaProjectionService::class.java).apply {
                action = ACTION_STOP
            }
            runCatching { context.startService(intent) }
        }
    }
}
