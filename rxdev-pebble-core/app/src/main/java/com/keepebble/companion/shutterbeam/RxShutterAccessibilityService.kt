package com.keepebble.companion.shutterbeam

import android.accessibilityservice.AccessibilityService
import android.accessibilityservice.GestureDescription
import android.annotation.SuppressLint
import android.app.KeyguardManager
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PixelFormat
import android.graphics.Rect
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.PowerManager
import android.provider.MediaStore
import android.util.Log
import android.view.Display
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import android.view.accessibility.AccessibilityEvent
import android.view.accessibility.AccessibilityNodeInfo
import android.widget.FrameLayout
import android.widget.TextView
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.suspendCancellableCoroutine
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors
import kotlin.coroutines.resume

/**
 * Accessibility service enabling zero-prompt screen capture (Android 11+ takeScreenshot),
 * screen wake + stock camera launching (including lockscreen secure camera), smart
 * shutter & front/back flip button detection, saved gesture tap fallback, and calibration.
 */
class RxShutterAccessibilityService : AccessibilityService() {
    private val mainHandler = Handler(Looper.getMainLooper())
    private val screenshotExecutor: ExecutorService = Executors.newSingleThreadExecutor()
    private var reusableBitmap: Bitmap? = null
    private var reusableCanvas: Canvas? = null
    private var reusablePixels: IntArray? = null
    private var reusableWidth: Int = 0
    private var reusableHeight: Int = 0
    private var calibrationView: View? = null

    @Volatile
    var activeForegroundPackage: String? = null
        private set

    override fun onServiceConnected() {
        super.onServiceConnected()
        instance = this
        _isConnected.value = true
        Log.i(TAG, "RxShutterAccessibilityService connected")
    }

    override fun onAccessibilityEvent(event: AccessibilityEvent?) {
        if (event?.eventType == AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED) {
            val pkg = event.packageName?.toString()
            if (!pkg.isNullOrBlank()) {
                activeForegroundPackage = pkg
            }
        }
    }

    override fun onInterrupt() {
        removeCalibrationOverlay()
    }

    override fun onDestroy() {
        removeCalibrationOverlay()
        screenshotExecutor.shutdownNow()
        reusableBitmap?.recycle()
        reusableBitmap = null
        reusableCanvas = null
        reusablePixels = null
        activeForegroundPackage = null
        instance = null
        _isConnected.value = false
        super.onDestroy()
    }

    fun isCameraInForeground(configuredPackage: String): Boolean {
        val pm = getSystemService(PowerManager::class.java)
        if (pm != null && !pm.isInteractive) {
            return false
        }
        val windowPkg = runCatching { rootInActiveWindow?.packageName?.toString() }
            .getOrNull()
            ?.takeIf { it.isNotBlank() }
        val pkg = (windowPkg ?: activeForegroundPackage).orEmpty().trim()
        if (pkg.isEmpty()) return false
        return matchesCameraPackage(pkg, configuredPackage)
    }

    fun launchCameraApp(cameraPackage: String) {
        wakeScreenAndLaunchCamera(this, cameraPackage)
    }

    /**
     * Closes an open system consent dialog (e.g., MediaProjection prompt) via GLOBAL_ACTION_BACK
     * without accepting it. Never clicks consent buttons or bypasses user confirmation.
     */
    fun dismissSystemDialogIfOpen(): Boolean {
        val windowPkg = runCatching { rootInActiveWindow?.packageName?.toString() }
            .getOrNull()
            ?.takeIf { it.isNotBlank() }
        val pkg = (windowPkg ?: activeForegroundPackage).orEmpty().lowercase()
        if (pkg == "com.android.systemui" || pkg == packageName.lowercase()) {
            return performGlobalAction(GLOBAL_ACTION_BACK)
        }
        return false
    }

    suspend fun triggerShutter(settings: ShutterbeamSettings): Boolean {
        if (settings.autoDetectShutter) {
            val root = runCatching { rootInActiveWindow }.getOrNull()
            if (root != null) {
                val targetNode = findMatchingClickableNode(root, SHUTTER_KEYWORDS)
                if (targetNode != null && clickOrTapNode(targetNode)) {
                    return true
                }
            }
        }

        val metrics = resources.displayMetrics
        val w = metrics.widthPixels.toFloat().coerceAtLeast(1f)
        val h = metrics.heightPixels.toFloat().coerceAtLeast(1f)
        val isLandscape = w > h
        val tapX = (if (isLandscape) settings.landscapeTapXFrac else settings.portraitTapXFrac) * w
        val tapY = (if (isLandscape) settings.landscapeTapYFrac else settings.portraitTapYFrac) * h
        return performTap(tapX, tapY)
    }

    suspend fun triggerSwitchCamera(settings: ShutterbeamSettings): Boolean {
        if (settings.autoDetectShutter) {
            val root = runCatching { rootInActiveWindow }.getOrNull()
            if (root != null) {
                val targetNode = findMatchingClickableNode(root, SWITCH_CAMERA_KEYWORDS)
                if (targetNode != null && clickOrTapNode(targetNode)) {
                    return true
                }
            }
        }

        val metrics = resources.displayMetrics
        val w = metrics.widthPixels.toFloat().coerceAtLeast(1f)
        val h = metrics.heightPixels.toFloat().coerceAtLeast(1f)
        val isLandscape = w > h
        val tapX = (if (isLandscape) settings.switchLandscapeTapXFrac else settings.switchPortraitTapXFrac) * w
        val tapY = (if (isLandscape) settings.switchLandscapeTapYFrac else settings.switchPortraitTapYFrac) * h
        return performTap(tapX, tapY)
    }

    private suspend fun clickOrTapNode(node: AccessibilityNodeInfo): Boolean {
        val rect = Rect()
        node.getBoundsInScreen(rect)
        if (!rect.isEmpty && rect.width() > 8 && rect.height() > 8) {
            if (performTap(rect.exactCenterX(), rect.exactCenterY())) {
                return true
            }
        }
        return node.performAction(AccessibilityNodeInfo.ACTION_CLICK)
    }

    suspend fun captureScreen(
        targetWidth: Int,
        targetHeight: Int,
        cropTopFrac: Float,
        cropBottomFrac: Float,
    ): IntArray? {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) {
            return null
        }

        return suspendCancellableCoroutine { cont ->
            try {
                takeScreenshot(
                    Display.DEFAULT_DISPLAY,
                    screenshotExecutor,
                    object : TakeScreenshotCallback {
                        override fun onSuccess(screenshot: ScreenshotResult) {
                            val hwBuffer = screenshot.hardwareBuffer
                            var hwBitmap: Bitmap? = null
                            var softCopy: Bitmap? = null
                            try {
                                hwBitmap = Bitmap.wrapHardwareBuffer(hwBuffer, screenshot.colorSpace)
                                if (hwBitmap == null) {
                                    if (cont.isActive) cont.resume(null)
                                    return
                                }
                                softCopy = hwBitmap.copy(Bitmap.Config.ARGB_8888, false)
                                val pixels = if (softCopy != null) {
                                    cropAndScale(
                                        source = softCopy,
                                        targetWidth = targetWidth,
                                        targetHeight = targetHeight,
                                        cropTopFrac = cropTopFrac,
                                        cropBottomFrac = cropBottomFrac,
                                    )
                                } else {
                                    null
                                }
                                if (cont.isActive) cont.resume(pixels)
                            } catch (t: Throwable) {
                                Log.w(TAG, "Screenshot conversion failed", t)
                                if (cont.isActive) cont.resume(null)
                            } finally {
                                softCopy?.recycle()
                                hwBitmap?.recycle()
                                hwBuffer.close()
                            }
                        }

                        override fun onFailure(errorCode: Int) {
                            if (errorCode != ERROR_TAKE_SCREENSHOT_INTERVAL_TIME_SHORT) {
                                Log.w(TAG, "takeScreenshot failed with errorCode=$errorCode")
                            }
                            if (cont.isActive) cont.resume(null)
                        }
                    },
                )
            } catch (t: Throwable) {
                Log.w(TAG, "takeScreenshot threw", t)
                if (cont.isActive) cont.resume(null)
            }
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    fun showCalibrationOverlay(
        bannerText: String = "Tap the stock camera's Shutter button to save coordinates",
        onPicked: (isLandscape: Boolean, xFrac: Float, yFrac: Float) -> Unit,
    ) {
        mainHandler.post {
            removeCalibrationOverlay()
            val wm = getSystemService(WindowManager::class.java) ?: return@post

            val overlay = FrameLayout(this).apply {
                setBackgroundColor(Color.argb(150, 26, 26, 26))
            }

            val guidePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                color = Color.parseColor("#D64545")
                style = Paint.Style.STROKE
                strokeWidth = 5f
            }
            val gridView = object : View(this) {
                override fun onDraw(canvas: Canvas) {
                    super.onDraw(canvas)
                    val cx = width / 2f
                    val cy = height * 0.85f
                    canvas.drawCircle(cx, cy, 42f, guidePaint)
                    canvas.drawLine(cx - 60f, cy, cx + 60f, cy, guidePaint)
                    canvas.drawLine(cx, cy - 60f, cx, cy + 60f, guidePaint)
                }
            }
            overlay.addView(
                gridView,
                FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT,
                ),
            )

            val banner = TextView(this).apply {
                text = bannerText
                setTextColor(Color.WHITE)
                setBackgroundColor(Color.parseColor("#A52929"))
                textSize = 15f
                gravity = Gravity.CENTER
                setPadding(32, 36, 32, 36)
            }
            overlay.addView(
                banner,
                FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.WRAP_CONTENT,
                    Gravity.TOP,
                ),
            )

            overlay.setOnTouchListener { v, event ->
                if (event.action == MotionEvent.ACTION_UP) {
                    val w = v.width.toFloat().coerceAtLeast(1f)
                    val h = v.height.toFloat().coerceAtLeast(1f)
                    val xFrac = (event.rawX / w).coerceIn(0.05f, 0.95f)
                    val yFrac = (event.rawY / h).coerceIn(0.05f, 0.95f)
                    val isLandscape = w > h
                    removeCalibrationOverlay()
                    onPicked(isLandscape, xFrac, yFrac)
                }
                true
            }

            val params = WindowManager.LayoutParams(
                WindowManager.LayoutParams.MATCH_PARENT,
                WindowManager.LayoutParams.MATCH_PARENT,
                WindowManager.LayoutParams.TYPE_ACCESSIBILITY_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN,
                PixelFormat.TRANSLUCENT,
            )
            runCatching {
                wm.addView(overlay, params)
                calibrationView = overlay
            }.onFailure { err ->
                Log.w(TAG, "Failed to add calibration overlay", err)
            }
        }
    }

    private fun removeCalibrationOverlay() {
        val view = calibrationView ?: return
        calibrationView = null
        val wm = getSystemService(WindowManager::class.java) ?: return
        runCatching { wm.removeView(view) }
    }

    private suspend fun performTap(x: Float, y: Float): Boolean = suspendCancellableCoroutine { cont ->
        val path = Path().apply { moveTo(x, y) }
        val stroke = GestureDescription.StrokeDescription(path, 0L, 40L)
        val gesture = GestureDescription.Builder().addStroke(stroke).build()
        val dispatched = dispatchGesture(
            gesture,
            object : GestureResultCallback() {
                override fun onCompleted(gestureDescription: GestureDescription?) {
                    if (cont.isActive) cont.resume(true)
                }

                override fun onCancelled(gestureDescription: GestureDescription?) {
                    if (cont.isActive) cont.resume(false)
                }
            },
            mainHandler,
        )
        if (!dispatched && cont.isActive) {
            cont.resume(false)
        }
    }

    private fun findMatchingClickableNode(
        node: AccessibilityNodeInfo,
        keywords: List<String>,
    ): AccessibilityNodeInfo? {
        if (node.isClickable) {
            val viewId = node.viewIdResourceName?.lowercase().orEmpty()
            val desc = node.contentDescription?.toString()?.lowercase().orEmpty()
            val text = node.text?.toString()?.lowercase().orEmpty()
            val matches = keywords.any { kw ->
                viewId.contains(kw) || desc.contains(kw) || text.contains(kw)
            }
            if (matches) return node
        }
        for (i in 0 until node.childCount) {
            val child = node.getChild(i) ?: continue
            val hit = findMatchingClickableNode(child, keywords)
            if (hit != null) return hit
        }
        return null
    }

    @Synchronized
    private fun cropAndScale(
        source: Bitmap,
        targetWidth: Int,
        targetHeight: Int,
        cropTopFrac: Float,
        cropBottomFrac: Float,
    ): IntArray {
        var bmp = reusableBitmap
        if (bmp == null || reusableWidth != targetWidth || reusableHeight != targetHeight) {
            bmp?.recycle()
            bmp = Bitmap.createBitmap(targetWidth, targetHeight, Bitmap.Config.ARGB_8888)
            reusableBitmap = bmp
            reusableCanvas = Canvas(bmp)
            reusableWidth = targetWidth
            reusableHeight = targetHeight
        }

        val srcW = source.width
        val srcH = source.height
        val topPx = (srcH * cropTopFrac).toInt().coerceIn(0, (srcH - 16).coerceAtLeast(0))
        val botPx = (srcH * cropBottomFrac).toInt().coerceIn(topPx + 16, srcH)
        val cropH = (botPx - topPx).coerceAtLeast(1)

        // Center-crop horizontally to match target watch aspect ratio without stretching
        val targetAspect = targetWidth.toFloat() / targetHeight.toFloat()
        val desiredSrcW = (cropH * targetAspect).toInt().coerceIn(16, srcW)
        val leftPx = ((srcW - desiredSrcW) / 2).coerceAtLeast(0)
        val srcRect = Rect(leftPx, topPx, (leftPx + desiredSrcW).coerceAtMost(srcW), botPx)
        val dstRect = Rect(0, 0, targetWidth, targetHeight)

        reusableCanvas?.drawBitmap(source, srcRect, dstRect, SMOOTH_PAINT)
        val needed = targetWidth * targetHeight
        var out = reusablePixels
        if (out == null || out.size != needed) {
            out = IntArray(needed)
            reusablePixels = out
        }
        bmp.getPixels(out, 0, targetWidth, 0, 0, targetWidth, targetHeight)
        return out
    }

    companion object {
        private const val TAG = "RxShutterA11y"
        private val SMOOTH_PAINT = Paint(Paint.FILTER_BITMAP_FLAG)

        private val COMMON_CAMERA_PACKAGES = setOf(
            "com.android.camera",
            "com.android.camera2",
            "com.miui.camera",
            "com.google.android.GoogleCamera",
            "com.sec.android.app.camera",
            "com.oplus.camera",
            "com.oneplus.camera",
            "net.sourceforge.opencamera",
        )

        private val SHUTTER_KEYWORDS = listOf(
            "shutter",
            "capture_button",
            "btn_shutter",
            "photo_button",
            "take_photo",
            "take picture",
            "camera_shutter",
        )

        private val SWITCH_CAMERA_KEYWORDS = listOf(
            "v9_camera_picker",
            "camera_picker",
            "switch_camera",
            "flip_camera",
            "front_back",
            "camera_switch",
            "toggle_camera",
            "switch to front",
            "switch to back",
            "switch to rear",
            "front camera",
            "rear camera",
            "rotate camera",
            "selfie",
        )

        @Volatile
        var instance: RxShutterAccessibilityService? = null
            private set

        private val _isConnected = MutableStateFlow(false)
        val isConnected: StateFlow<Boolean> = _isConnected.asStateFlow()

        fun matchesCameraPackage(pkg: String, configuredPackage: String): Boolean {
            if (pkg.isBlank()) return false
            val configured = configuredPackage.trim()
            if (configured.isNotEmpty() && pkg.equals(configured, ignoreCase = true)) return true
            if (COMMON_CAMERA_PACKAGES.any { it.equals(pkg, ignoreCase = true) }) return true
            return pkg.lowercase().contains(".camera")
        }

        @Suppress("DEPRECATION")
        fun wakeScreenAndLaunchCamera(context: Context, cameraPackage: String): Boolean {
            val appCtx = context.applicationContext
            runCatching {
                val pm = appCtx.getSystemService(PowerManager::class.java)
                if (pm != null) {
                    val wl = pm.newWakeLock(
                        PowerManager.SCREEN_BRIGHT_WAKE_LOCK or
                            PowerManager.ACQUIRE_CAUSES_WAKEUP or
                            PowerManager.ON_AFTER_RELEASE,
                        "RxDevPebbleCore:ShutterbeamWake",
                    )
                    wl.acquire(3500L)
                }
            }.onFailure { err ->
                Log.w(TAG, "WakeLock acquisition failed", err)
            }

            val km = appCtx.getSystemService(KeyguardManager::class.java)
            if (km != null && km.isKeyguardLocked) {
                val secureIntent = Intent(MediaStore.INTENT_ACTION_STILL_IMAGE_CAMERA_SECURE).apply {
                    addFlags(
                        Intent.FLAG_ACTIVITY_NEW_TASK or
                            Intent.FLAG_ACTIVITY_CLEAR_TOP or
                            Intent.FLAG_ACTIVITY_SINGLE_TOP,
                    )
                }
                val startedSecure = runCatching {
                    appCtx.startActivity(secureIntent)
                    true
                }.getOrDefault(false)
                if (startedSecure) return true
            }

            return launchCameraPackage(appCtx, cameraPackage)
        }

        fun launchCameraPackage(context: Context, cameraPackage: String): Boolean {
            val pm = context.packageManager
            val explicit = pm.getLaunchIntentForPackage(cameraPackage)
                ?.apply { addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP) }
            if (explicit != null) {
                return runCatching {
                    context.startActivity(explicit)
                    true
                }.getOrDefault(false)
            }
            val fallback = Intent(MediaStore.INTENT_ACTION_STILL_IMAGE_CAMERA).apply {
                addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            }
            return runCatching {
                context.startActivity(fallback)
                true
            }.getOrDefault(false)
        }
    }
}
