package com.burnermanx.emotionalsense.metro

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.media.AudioAttributes
import android.os.Build
import android.os.SystemClock
import android.os.VibrationAttributes
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.view.HapticFeedbackConstants
import android.view.MotionEvent
import android.view.View
import kotlin.math.PI
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.min
import kotlin.math.roundToInt
import kotlin.math.sin

/**
 * Adaptive & Classic on-screen touch controller overlay for Android.
 *
 * - Themes per edition: White & Gold for Clazziquai (`ce_kr`), Black & Ruby for Black Square (`bs_kr`).
 * - Adaptive mode:
 *   - Active gameplay: 2B / 4B / 4B FX / 5B / 6B / 6B FX (C3-A open fan) curved petals with 1-thumb chord
 *     bridges, nested bottom FX L / FX R arcs, curved Fever arc above the right fan (when manual Fever is
 *     available), top-right bezel pause icon, and a left-side floating 360° dynamic-origin analog stick.
 *   - Menus: sculpted D-pad + Confirm/Back (respecting `confirm=cross`) + contextual Song Select
 *     (Equip / Effector / Select Mode / L / R), Title (Start), Pause (L / R / Start), and Host Options (L / R).
 * - Classic mode: sculpted D-pad + face diamond + L/R/SELECT/START outside the center lane + floating 360° stick.
 * - Button illustrations dynamically match `buttons` (`PlayStation`, `Xbox`, `SteamDeck`, `Nintendo`, `Keyboard`).
 * - Gentle tick haptic feedback on rising-edge button presses and analog engagement.
 */
class TouchControlsOverlay(
    context: Context,
    edition: String,
    private val touchLayout: String,
    initialHapticsLevel: Int,
    initialStyle: Int,
    initialConfirmSwap: Boolean,
) : View(context) {

    companion object {
        const val B_SELECT = 0x0001
        const val B_START = 0x0008
        const val B_UP = 0x0010
        const val B_RIGHT = 0x0020
        const val B_DOWN = 0x0040
        const val B_LEFT = 0x0080
        const val B_L = 0x0100
        const val B_R = 0x0200
        const val B_TRI = 0x1000
        const val B_CIR = 0x2000
        const val B_CROSS = 0x4000
        const val B_SQ = 0x8000

        const val BTN_PLAYSTATION = 0
        const val BTN_XBOX = 1
        const val BTN_NINTENDO = 2
        const val BTN_KEYBOARD = 3
        const val BTN_STEAMDECK = 4

        const val SCENE_MENU_GENERAL = 0
        const val SCENE_BOOT_OR_TITLE = 1
        const val SCENE_SONG_SELECT = 2
        const val SCENE_GAMEPLAY_ACTIVE = 3
        const val SCENE_GAMEPLAY_PAUSED = 4
        const val SCENE_HOST_DIALOG_CONFIRM = 5
        const val SCENE_HOST_DIALOG_OPTIONS = 6
        const val SCENE_RESULT = 7
        const val SCENE_CALIBRATE_TAP = 8

        private const val ANALOG_CENTER = 128
        private const val STICK_DEADZONE = 0.10f
        private const val ELASTIC_FOLLOW_RATIO = 1.25f
        private const val HINT_HOLD_MS = 2800L
        private const val HINT_FADE_MS = 1000L
        private const val ANALOG_HINT_HOLD_MS = 1200L
        private const val ANALOG_HINT_FADE_MS = 600L
    }

    private enum class NoteTone {
        NONE,
        BLUE_NOTE,
        LEFT_RED_STRIPE,
        RIGHT_BLUE_STRIPE,
    }

    private enum class ShapeKind {
        ARC_SECTOR,
        ROUND_RECT,
        CIRCLE,
        BRIDGE,
    }

    private enum class GlyphKind {
        NONE,
        ARROW_L,
        ARROW_U,
        ARROW_R,
        ARROW_D,
        FACE_SQ,
        FACE_TRI,
        FACE_CIR,
        FACE_CROSS,
        SHOULDER_L,
        SHOULDER_R,
        FX_L,
        FX_R,
        FEVER,
        SELECT_MODE,
        START_BTN,
        PAUSE_ICON,
        TAP_BTN,
        CONFIRM_SUB,
        BACK_SUB,
        EQUIP_SUB,
        EFFECT_SUB,
    }

    private class Palette(
        val fillPrimary: Int,
        val fillSecondary: Int,
        val fillPressed: Int,
        val fillAccent: Int,
        val edgeNormal: Int,
        val edgeAccent: Int,
        val edgePressed: Int,
        val bridgeFill: Int,
        val bridgeEdge: Int,
        val ink: Int,
        val inkAccent: Int,
        val shadow: Int,
        val stickBg: Int,
        val stickRing: Int,
        val stickKnob: Int,
        val isLight: Boolean,
        val blueFill: Int,
        val blueEdge: Int,
        val blueDetail: Int,
        val leftRedStripe: Int,
        val rightBlueStripe: Int,
    )

    private class Control(
        val bit: Int,
        val shape: ShapeKind,
        val glyph: GlyphKind,
        val subGlyph: GlyphKind = GlyphKind.NONE,
        val tier: Int = 0, // 0=primary, 1=secondary, 2=accent
        val noteTone: NoteTone = NoteTone.NONE,
    ) {
        val rect = RectF()
        val path = Path()
        var cx = 0f
        var cy = 0f
        var rIn = 0f
        var rOut = 0f
        var aStart = 0f // degrees, standard screen coords (0=right, 90=down, -90=up)
        var aSweep = 0f
        var radius = 0f
        var corner = 0f
        var hitPad = 0f
    }

    private val palette: Palette = if (edition == "ce_kr") {
        Palette(
            fillPrimary = Color.argb(172, 252, 249, 240),
            fillSecondary = Color.argb(176, 245, 233, 200),
            fillPressed = Color.argb(222, 250, 214, 92),
            fillAccent = Color.argb(188, 249, 224, 132),
            edgeNormal = Color.argb(255, 196, 148, 14),
            edgeAccent = Color.argb(255, 154, 110, 8),
            edgePressed = Color.argb(255, 120, 82, 4),
            bridgeFill = Color.argb(210, 235, 190, 40),
            bridgeEdge = Color.argb(245, 255, 246, 205),
            ink = Color.argb(255, 36, 28, 14),
            inkAccent = Color.argb(255, 142, 98, 6),
            shadow = Color.argb(52, 26, 18, 4),
            stickBg = Color.argb(172, 252, 248, 238),
            stickRing = Color.argb(255, 190, 144, 12),
            stickKnob = Color.argb(245, 212, 162, 22),
            isLight = true,
            blueFill = Color.argb(184, 32, 138, 232),
            blueEdge = Color.rgb(160, 224, 255),
            blueDetail = Color.rgb(245, 252, 255),
            leftRedStripe = Color.rgb(230, 36, 72),
            rightBlueStripe = Color.rgb(36, 132, 238),
        )
    } else {
        Palette(
            fillPrimary = Color.argb(162, 16, 14, 20),
            fillSecondary = Color.argb(170, 28, 16, 24),
            fillPressed = Color.argb(216, 218, 24, 86),
            fillAccent = Color.argb(182, 92, 14, 42),
            edgeNormal = Color.argb(220, 185, 175, 190),
            edgeAccent = Color.argb(255, 236, 24, 92),
            edgePressed = Color.argb(255, 255, 175, 200),
            bridgeFill = Color.argb(210, 236, 24, 92),
            bridgeEdge = Color.argb(240, 255, 140, 176),
            ink = Color.argb(255, 244, 242, 248),
            inkAccent = Color.argb(255, 255, 112, 156),
            shadow = Color.argb(96, 0, 0, 0),
            stickBg = Color.argb(166, 18, 16, 22),
            stickRing = Color.argb(245, 236, 24, 92),
            stickKnob = Color.argb(245, 236, 24, 92),
            isLight = false,
            blueFill = Color.argb(184, 18, 114, 228),
            blueEdge = Color.rgb(92, 206, 255),
            blueDetail = Color.rgb(240, 250, 255),
            leftRedStripe = Color.rgb(255, 50, 94),
            rightBlueStripe = Color.rgb(60, 160, 255),
        )
    }

    private val vibrator: Vibrator? = run {
        if (Build.VERSION.SDK_INT >= 31) {
            (context.getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager)?.defaultVibrator
        } else {
            @Suppress("DEPRECATION")
            context.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
        }
    }

    private val hasAmpControl: Boolean = vibrator?.hasAmplitudeControl() == true

    private val supportsPrimitiveTick: Boolean = if (Build.VERSION.SDK_INT >= 31) {
        vibrator?.areAllPrimitivesSupported(VibrationEffect.Composition.PRIMITIVE_TICK) == true
    } else {
        false
    }

    private val supportsEffectTick: Boolean = if (Build.VERSION.SDK_INT >= 30) {
        vibrator?.areEffectsSupported(VibrationEffect.EFFECT_TICK)?.firstOrNull() ==
            Vibrator.VIBRATION_EFFECT_SUPPORT_YES
    } else {
        false
    }

    // Indexed by level: 0=off(unused), 1=low, 2=medium, 3=high
    private val levelEffects: Array<VibrationEffect?> = arrayOf(
        null,
        buildLevelEffect(1),
        buildLevelEffect(2),
        buildLevelEffect(3),
    )

    private fun buildLevelEffect(level: Int): VibrationEffect? {
        if (Build.VERSION.SDK_INT >= 31 && supportsPrimitiveTick) {
            val scale = when (level) {
                1 -> 0.35f
                3 -> 1.0f
                else -> 0.65f
            }
            return VibrationEffect.startComposition()
                .addPrimitive(VibrationEffect.Composition.PRIMITIVE_TICK, scale)
                .compose()
        }
        if (Build.VERSION.SDK_INT >= 29 && supportsEffectTick && hasAmpControl) {
            return when (level) {
                1 -> VibrationEffect.createPredefined(VibrationEffect.EFFECT_TICK)
                3 -> VibrationEffect.createPredefined(VibrationEffect.EFFECT_CLICK)
                else -> VibrationEffect.createOneShot(14L, 130)
            }
        }
        if (hasAmpControl) {
            val ms = when (level) {
                1 -> 12L
                3 -> 22L
                else -> 16L
            }
            val amp = when (level) {
                1 -> 70
                3 -> 200
                else -> 125
            }
            return VibrationEffect.createOneShot(ms, amp)
        }
        // Basic ERM coin motors without amplitude control (e.g. SM-M526B LEVEL_TO_TOUCH_MAGNITUDE = [0, 45, 55, 70])
        val ms = when (level) {
            1 -> 45L
            3 -> 70L
            else -> 55L
        }
        return VibrationEffect.createOneShot(ms, VibrationEffect.DEFAULT_AMPLITUDE)
    }

    @Suppress("DEPRECATION")
    private val gameAudioAttrs: AudioAttributes = AudioAttributes.Builder()
        .setUsage(AudioAttributes.USAGE_GAME)
        .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
        .build()

    private val gameVibAttrs: VibrationAttributes? = if (Build.VERSION.SDK_INT >= 33) {
        VibrationAttributes.createForUsage(VibrationAttributes.USAGE_MEDIA)
    } else {
        null
    }

    private var lastHapticMs = 0L

    private val controls = ArrayList<Control>(16)
    private val tmpRect = RectF()
    private val tmpPath = Path()

    private val shadowPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.FILL }
    private val fillPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.FILL }
    private val strokePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeJoin = Paint.Join.ROUND
        strokeCap = Paint.Cap.ROUND
    }
    private val glyphStrokePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeJoin = Paint.Join.ROUND
        strokeCap = Paint.Cap.ROUND
    }
    private val glyphFillPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.FILL }
    private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        textAlign = Paint.Align.CENTER
        isFakeBoldText = true
    }
    private val subTextPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        textAlign = Paint.Align.CENTER
        isFakeBoldText = true
    }

    private var viewW = 0
    private var viewH = 0
    private var sceneKind = SCENE_BOOT_OR_TITLE
    private var pattern = 1 // 0=2B, 1=4B, 2=5B, 3=6B, 4=4BFX, 5=6BFX
    private var showManualFever = false
    private var btnStyle = initialStyle
    private var confirmSwap = initialConfirmSwap
    private var hapticsLevel = initialHapticsLevel.coerceIn(0, 3)
    private var lastPackedCtx = Int.MIN_VALUE

    private var mask = 0
    private var stickLx = ANALOG_CENTER
    private var stickLy = ANALOG_CENTER
    private var analogPointerId = -1
    private var analogOriginX = 0f
    private var analogOriginY = 0f
    private var analogKnobX = 0f
    private var analogKnobY = 0f
    private var stickRadius = 90f
    private var idleHintCx = 0f
    private var idleHintCy = 0f
    private var idleHintRadius = 64f
    private var showIdleStickHint = false
    private var gameplayStartMs = 0L

    init {
        setWillNotDraw(false)
        isHapticFeedbackEnabled = true
    }

    fun resetState() {
        mask = 0
        stickLx = ANALOG_CENTER
        stickLy = ANALOG_CENTER
        analogPointerId = -1
        GameActivity.safeSetTouchState(0, ANALOG_CENTER, ANALOG_CENTER, 0)
        invalidate()
    }

    fun updateContext(packed: Int) {
        if (packed == lastPackedCtx) return
        lastPackedCtx = packed
        val valid = (packed and (1 shl 12)) != 0
        if (!valid) return

        val newScene = packed and 0xF
        val newPattern = (packed shr 4) and 0x7
        val newFever = ((packed shr 7) and 1) != 0
        val newStyle = (packed shr 8) and 0x7
        val newSwap = ((packed shr 11) and 1) != 0
        hapticsLevel = (packed shr 13) and 0x3

        val layoutDirty = newScene != sceneKind ||
            newPattern != pattern ||
            newFever != showManualFever ||
            newSwap != confirmSwap

        sceneKind = newScene
        pattern = newPattern
        showManualFever = newFever
        btnStyle = newStyle
        confirmSwap = newSwap

        if (layoutDirty && viewW > 0 && viewH > 0) {
            rebuildLayout()
        }
        invalidate()
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        viewW = w
        viewH = h
        if (w > 0 && h > 0) {
            rebuildLayout()
        }
    }

    private fun rebuildLayout() {
        controls.clear()
        val w = viewW.toFloat()
        val h = viewH.toFloat()
        val u = min(w, h)
        stickRadius = u * 0.115f
        idleHintRadius = u * 0.088f
        idleHintCx = w * 0.145f
        idleHintCy = h * 0.245f

        if (sceneKind == SCENE_CALIBRATE_TAP) {
            addRoundRect(B_START, w - u * 0.072f, u * 0.082f, u * 0.095f, u * 0.095f, u * 0.024f, GlyphKind.PAUSE_ICON)
            addRoundRect(B_UP, w * 0.165f, h * 0.70f, u * 0.34f, u * 0.24f, u * 0.072f, GlyphKind.TAP_BTN, tier = 2)
            showIdleStickHint = false
            return
        }

        if (touchLayout == "classic") {
            buildClassicLayout(w, h, u)
            showIdleStickHint = true
            return
        }

        if (sceneKind == SCENE_GAMEPLAY_ACTIVE) {
            buildAdaptiveGameplay(w, h, u)
            showIdleStickHint = true
            gameplayStartMs = SystemClock.uptimeMillis()
        } else {
            buildAdaptiveMenu(w, h, u)
            showIdleStickHint = false
            if (analogPointerId != -1) {
                analogPointerId = -1
                stickLx = ANALOG_CENTER
                stickLy = ANALOG_CENTER
            }
        }
    }

    private fun buildAdaptiveGameplay(w: Float, h: Float, u: Float) {
        // Discreet pause icon in top-right bezel
        addRoundRect(B_START, w - u * 0.072f, u * 0.082f, u * 0.095f, u * 0.095f, u * 0.024f, GlyphKind.PAUSE_ICON)

        when (pattern) {
            0 -> {
                // 2B: tilted outward/downward symmetrically (both outer lanes red-striped)
                val cy = h * 1.04f
                val rIn = u * 0.21f
                val rOut = u * 0.45f
                addArcPetal(B_LEFT, w * 0.20f, cy, rIn, rOut, -142f, 54f, GlyphKind.ARROW_L, noteTone = NoteTone.LEFT_RED_STRIPE)
                addArcPetal(B_CIR, w * 0.80f, cy, rIn, rOut, -92f, 54f, GlyphKind.FACE_CIR, noteTone = NoteTone.LEFT_RED_STRIPE)
            }
            1, 4 -> {
                // 4B & 4B FX: outer buttons (◄ / ○) red-striped, upper buttons (▲ / △) full blue
                val hasFx = (pattern == 4)
                val cy = if (hasFx) h * 1.01f else h * 1.06f
                val rIn = u * 0.21f
                val rOut = u * 0.44f
                addArcPetal(B_LEFT, w * 0.21f, cy, rIn, rOut, -152f, 40f, GlyphKind.ARROW_L, noteTone = NoteTone.LEFT_RED_STRIPE)
                addArcPetal(B_UP, w * 0.21f, cy, rIn, rOut, -108f, 40f, GlyphKind.ARROW_U, tier = 1, noteTone = NoteTone.BLUE_NOTE)
                addPolarBridge(B_LEFT or B_UP, w * 0.21f, cy, (rIn + rOut) * 0.5f, -110f, u * 0.040f)

                addArcPetal(B_TRI, w * 0.79f, cy, rIn, rOut, -112f, 40f, GlyphKind.FACE_TRI, tier = 1, noteTone = NoteTone.BLUE_NOTE)
                addArcPetal(B_CIR, w * 0.79f, cy, rIn, rOut, -68f, 40f, GlyphKind.FACE_CIR, noteTone = NoteTone.LEFT_RED_STRIPE)
                addPolarBridge(B_TRI or B_CIR, w * 0.79f, cy, (rIn + rOut) * 0.5f, -70f, u * 0.040f)

                if (hasFx) {
                    addArcPetal(B_L, w * 0.21f, cy, u * 0.085f, u * 0.185f, -148f, 76f, GlyphKind.FX_L, tier = 1)
                    addArcPetal(B_R, w * 0.79f, cy, u * 0.085f, u * 0.185f, -108f, 76f, GlyphKind.FX_R, tier = 1)
                }
            }
            else -> {
                // 5B (2), 6B (3), 6B FX (5): C3-A Open 3-petal fan tilted so outer keys sit slightly lower
                // In 5B: ◄ and ○ are red-striped, ▲ and △ are blue, and shared center lane (► and □) is blue-striped.
                // In 6B/6B FX: left grey keys (◄ / ►) are red-striped, right grey keys (□ / ○) are blue-striped.
                val hasFx = (pattern == 5)
                val is5B = (pattern == 2)
                val cy = if (hasFx) h * 1.01f else h * 1.06f
                val rIn = u * 0.215f
                val rOut = u * 0.44f
                val leftInnerTone = if (is5B) NoteTone.RIGHT_BLUE_STRIPE else NoteTone.LEFT_RED_STRIPE
                val outerRightTone = if (is5B) NoteTone.LEFT_RED_STRIPE else NoteTone.RIGHT_BLUE_STRIPE
                addArcPetal(B_LEFT, w * 0.195f, cy, rIn, rOut, -146f, 32f, GlyphKind.ARROW_L, noteTone = NoteTone.LEFT_RED_STRIPE)
                addArcPetal(B_UP, w * 0.195f, cy, rIn, rOut, -111f, 32f, GlyphKind.ARROW_U, tier = 1, noteTone = NoteTone.BLUE_NOTE)
                addArcPetal(B_RIGHT, w * 0.195f, cy, rIn, rOut, -76f, 32f, GlyphKind.ARROW_R, noteTone = leftInnerTone)
                addPolarBridge(B_LEFT or B_UP, w * 0.195f, cy, (rIn + rOut) * 0.5f, -112.5f, u * 0.036f)
                addPolarBridge(B_UP or B_RIGHT, w * 0.195f, cy, (rIn + rOut) * 0.5f, -77.5f, u * 0.036f)

                addArcPetal(B_SQ, w * 0.805f, cy, rIn, rOut, -136f, 32f, GlyphKind.FACE_SQ, noteTone = NoteTone.RIGHT_BLUE_STRIPE)
                addArcPetal(B_TRI, w * 0.805f, cy, rIn, rOut, -101f, 32f, GlyphKind.FACE_TRI, tier = 1, noteTone = NoteTone.BLUE_NOTE)
                addArcPetal(B_CIR, w * 0.805f, cy, rIn, rOut, -66f, 32f, GlyphKind.FACE_CIR, noteTone = outerRightTone)
                addPolarBridge(B_SQ or B_TRI, w * 0.805f, cy, (rIn + rOut) * 0.5f, -102.5f, u * 0.036f)
                addPolarBridge(B_TRI or B_CIR, w * 0.805f, cy, (rIn + rOut) * 0.5f, -67.5f, u * 0.036f)

                if (hasFx) {
                    addArcPetal(B_L, w * 0.195f, cy, u * 0.085f, u * 0.188f, -142f, 86f, GlyphKind.FX_L, tier = 1)
                    addArcPetal(B_R, w * 0.805f, cy, u * 0.085f, u * 0.188f, -124f, 86f, GlyphKind.FX_R, tier = 1)
                }
            }
        }

        // FEVER in the same curved FX arc style, aligned above the tilted right fan
        if (showManualFever) {
            val fCx = when (pattern) {
                0 -> w * 0.80f
                1, 4 -> w * 0.79f
                else -> w * 0.805f
            }
            val fCy = when (pattern) {
                0 -> h * 1.04f
                1 -> h * 1.06f
                4 -> h * 1.01f
                5 -> h * 1.01f
                else -> h * 1.06f
            }
            addArcPetal(B_CROSS, fCx, fCy, u * 0.475f, u * 0.56f, -104f, 48f, GlyphKind.FEVER, tier = 2)
        }
    }

    private fun buildAdaptiveMenu(w: Float, h: Float, u: Float) {
        val confirmBit = if (confirmSwap) B_CROSS else B_CIR
        val confirmGlyph = if (confirmSwap) GlyphKind.FACE_CROSS else GlyphKind.FACE_CIR

        if (sceneKind == SCENE_RESULT) {
            addRoundRect(
                confirmBit, w * 0.865f, h * 0.705f, u * 0.185f, u * 0.185f, u * 0.052f,
                confirmGlyph, sub = GlyphKind.CONFIRM_SUB, tier = 2,
            )
            return
        }

        // Sculpted D-pad (bottom-left) + diagonal chord bridges
        val dx = w * 0.175f
        val dy = h * 0.695f
        val step = u * 0.145f
        val armW = u * 0.132f
        val armH = u * 0.128f
        val rad = u * 0.028f
        addRoundRect(B_UP, dx, dy - step, armW, armH, rad, GlyphKind.ARROW_U)
        addRoundRect(B_DOWN, dx, dy + step, armW, armH, rad, GlyphKind.ARROW_D)
        addRoundRect(B_LEFT, dx - step, dy, armH, armW, rad, GlyphKind.ARROW_L)
        addRoundRect(B_RIGHT, dx + step, dy, armH, armW, rad, GlyphKind.ARROW_R)

        // Confirm (primary, larger) + Back (secondary) on bottom-right
        val cancelBit = if (confirmSwap) B_CIR else B_CROSS
        val cancelGlyph = if (confirmSwap) GlyphKind.FACE_CIR else GlyphKind.FACE_CROSS

        addRoundRect(
            confirmBit, w * 0.865f, h * 0.705f, u * 0.185f, u * 0.185f, u * 0.052f,
            confirmGlyph, sub = GlyphKind.CONFIRM_SUB, tier = 2,
        )
        addRoundRect(
            cancelBit, w * 0.768f, h * 0.785f, u * 0.155f, u * 0.155f, u * 0.044f,
            cancelGlyph, sub = GlyphKind.BACK_SUB,
        )

        when (sceneKind) {
            SCENE_SONG_SELECT -> {
                // L / R (Speed) + SELECT (Mode in Freestyle) + Equip (□ / Y) + Effector (△ / X)
                addRoundRect(B_L, w * 0.155f, u * 0.105f, u * 0.165f, u * 0.074f, u * 0.026f, GlyphKind.SHOULDER_L, tier = 1)
                addRoundRect(B_R, w * 0.845f, u * 0.105f, u * 0.165f, u * 0.074f, u * 0.026f, GlyphKind.SHOULDER_R, tier = 1)
                addRoundRect(B_SELECT, w * 0.165f, h * 0.365f, u * 0.195f, u * 0.072f, u * 0.024f, GlyphKind.SELECT_MODE, tier = 1)
                addRoundRect(
                    B_SQ, w * 0.452f, u * 0.088f, u * 0.155f, u * 0.095f, u * 0.026f,
                    GlyphKind.FACE_SQ, sub = GlyphKind.EQUIP_SUB, tier = 1,
                )
                addRoundRect(
                    B_TRI, w * 0.548f, u * 0.088f, u * 0.155f, u * 0.095f, u * 0.026f,
                    GlyphKind.FACE_TRI, sub = GlyphKind.EFFECT_SUB, tier = 1,
                )
            }
            SCENE_GAMEPLAY_PAUSED -> {
                // L / R for Speed Slider + START to resume
                addRoundRect(B_L, w * 0.155f, u * 0.105f, u * 0.165f, u * 0.074f, u * 0.026f, GlyphKind.SHOULDER_L, tier = 1)
                addRoundRect(B_R, w * 0.845f, u * 0.105f, u * 0.165f, u * 0.074f, u * 0.026f, GlyphKind.SHOULDER_R, tier = 1)
                addRoundRect(B_START, w * 0.855f, h * 0.49f, u * 0.165f, u * 0.074f, u * 0.026f, GlyphKind.START_BTN)
            }
            SCENE_HOST_DIALOG_OPTIONS -> {
                // L / R for options tabs
                addRoundRect(B_L, w * 0.155f, u * 0.105f, u * 0.165f, u * 0.074f, u * 0.026f, GlyphKind.SHOULDER_L, tier = 1)
                addRoundRect(B_R, w * 0.845f, u * 0.105f, u * 0.165f, u * 0.074f, u * 0.026f, GlyphKind.SHOULDER_R, tier = 1)
            }
        }
    }

    private fun buildClassicLayout(w: Float, h: Float, u: Float) {
        // Top shoulders & discreet SELECT / START outside center lane
        addRoundRect(B_L, w * 0.16f, u * 0.10f, u * 0.22f, u * 0.082f, u * 0.028f, GlyphKind.SHOULDER_L, tier = 1)
        addRoundRect(B_R, w * 0.84f, u * 0.10f, u * 0.22f, u * 0.082f, u * 0.028f, GlyphKind.SHOULDER_R, tier = 1)
        addRoundRect(B_SELECT, w * 0.285f, u * 0.10f, u * 0.135f, u * 0.064f, u * 0.022f, GlyphKind.SELECT_MODE)
        addRoundRect(B_START, w * 0.715f, u * 0.10f, u * 0.145f, u * 0.064f, u * 0.022f, GlyphKind.START_BTN)

        // Sculpted D-pad bottom-left
        val dx = w * 0.175f
        val dy = h * 0.68f
        val arm = u * 0.145f
        val bw = u * 0.136f
        val bh = u * 0.138f
        val rr = u * 0.030f
        addRoundRect(B_UP, dx, dy - arm, bw, bh, rr, GlyphKind.ARROW_U, tier = 1)
        addRoundRect(B_DOWN, dx, dy + arm, bw, bh, rr, GlyphKind.ARROW_D)
        addRoundRect(B_LEFT, dx - arm, dy, bh, bw, rr, GlyphKind.ARROW_L)
        addRoundRect(B_RIGHT, dx + arm, dy, bh, bw, rr, GlyphKind.ARROW_R)

        // Face diamond bottom-right
        val fx = w * 0.825f
        val fy = h * 0.68f
        val fsp = u * 0.150f
        val fr = u * 0.078f
        addCircle(B_TRI, fx, fy - fsp, fr, GlyphKind.FACE_TRI, tier = 1)
        addCircle(B_CIR, fx + fsp, fy, fr, GlyphKind.FACE_CIR)
        addCircle(B_CROSS, fx, fy + fsp, fr, GlyphKind.FACE_CROSS)
        addCircle(B_SQ, fx - fsp, fy, fr, GlyphKind.FACE_SQ)
    }

    private fun addRoundRect(
        bit: Int,
        cx: Float,
        cy: Float,
        bw: Float,
        bh: Float,
        corner: Float,
        glyph: GlyphKind,
        sub: GlyphKind = GlyphKind.NONE,
        tier: Int = 0,
    ) {
        val c = Control(bit, ShapeKind.ROUND_RECT, glyph, sub, tier)
        c.cx = cx
        c.cy = cy
        c.corner = corner
        c.hitPad = min(bw, bh) * 0.12f
        c.rect.set(cx - bw * 0.5f, cy - bh * 0.5f, cx + bw * 0.5f, cy + bh * 0.5f)
        controls.add(c)
    }

    private fun addCircle(
        bit: Int,
        cx: Float,
        cy: Float,
        rad: Float,
        glyph: GlyphKind,
        tier: Int = 0,
    ) {
        val c = Control(bit, ShapeKind.CIRCLE, glyph, GlyphKind.NONE, tier)
        c.cx = cx
        c.cy = cy
        c.radius = rad
        c.hitPad = rad * 0.18f
        c.rect.set(cx - rad, cy - rad, cx + rad, cy + rad)
        controls.add(c)
    }

    private fun addArcPetal(
        bit: Int,
        cx: Float,
        cy: Float,
        rIn: Float,
        rOut: Float,
        aStart: Float,
        aSweep: Float,
        glyph: GlyphKind,
        tier: Int = 0,
        noteTone: NoteTone = NoteTone.NONE,
    ) {
        val c = Control(bit, ShapeKind.ARC_SECTOR, glyph, GlyphKind.NONE, tier, noteTone)
        c.cx = cx
        c.cy = cy
        c.rIn = rIn
        c.rOut = rOut
        c.aStart = aStart
        c.aSweep = aSweep
        c.hitPad = (rOut - rIn) * 0.10f

        c.path.reset()
        tmpRect.set(cx - rOut, cy - rOut, cx + rOut, cy + rOut)
        c.path.arcTo(tmpRect, aStart, aSweep, true)
        tmpRect.set(cx - rIn, cy - rIn, cx + rIn, cy + rIn)
        c.path.arcTo(tmpRect, aStart + aSweep, -aSweep, false)
        c.path.close()
        c.path.computeBounds(c.rect, true)
        controls.add(c)
    }

    private fun addPolarBridge(bit: Int, cx: Float, cy: Float, rMid: Float, angleDeg: Float, rad: Float) {
        val radAng = angleDeg * (PI / 180.0)
        val bx = cx + rMid * cos(radAng).toFloat()
        val by = cy + rMid * sin(radAng).toFloat()
        val c = Control(bit, ShapeKind.BRIDGE, GlyphKind.NONE)
        c.cx = bx
        c.cy = by
        c.radius = rad
        c.hitPad = 0f
        c.rect.set(bx - rad, by - rad, bx + rad, by + rad)
        controls.add(c)
    }

    private fun hitTestControl(x: Float, y: Float): Int {
        // 1) Chord bridges first so 1-thumb gap presses trigger multi-note chords reliably
        for (i in 0 until controls.size) {
            val c = controls[i]
            if (c.shape == ShapeKind.BRIDGE) {
                val dx = x - c.cx
                val dy = y - c.cy
                if (dx * dx + dy * dy <= c.radius * c.radius) return c.bit
            }
        }
        // 2) Exact geometry pass
        for (i in 0 until controls.size) {
            val c = controls[i]
            if (c.shape == ShapeKind.BRIDGE) continue
            if (hitControl(c, x, y, 0f)) return c.bit
        }
        // 3) Generous padded pass
        for (i in 0 until controls.size) {
            val c = controls[i]
            if (c.shape == ShapeKind.BRIDGE) continue
            if (hitControl(c, x, y, c.hitPad)) return c.bit
        }
        return 0
    }

    private fun hitControl(c: Control, x: Float, y: Float, pad: Float): Boolean {
        return when (c.shape) {
            ShapeKind.ROUND_RECT -> {
                x >= c.rect.left - pad && x <= c.rect.right + pad &&
                    y >= c.rect.top - pad && y <= c.rect.bottom + pad
            }
            ShapeKind.CIRCLE, ShapeKind.BRIDGE -> {
                val r = c.radius + pad
                val dx = x - c.cx
                val dy = y - c.cy
                dx * dx + dy * dy <= r * r
            }
            ShapeKind.ARC_SECTOR -> {
                val dx = x - c.cx
                val dy = y - c.cy
                val r = hypot(dx, dy)
                if (r < c.rIn - pad || r > c.rOut + pad) return false
                var ang = (atan2(dy.toDouble(), dx.toDouble()) * 180.0 / PI).toFloat()
                val padDeg = (pad / ((c.rIn + c.rOut) * 0.5f).coerceAtLeast(1f)) * (180f / PI.toFloat())
                val start = c.aStart - padDeg
                val sweep = c.aSweep + padDeg * 2f
                while (ang < start) ang += 360f
                while (ang >= start + 360f) ang -= 360f
                ang <= start + sweep
            }
        }
    }

    private fun vibrateWithEffect(vib: Vibrator, effect: VibrationEffect) {
        if (Build.VERSION.SDK_INT >= 33 && gameVibAttrs != null) {
            vib.vibrate(effect, gameVibAttrs)
        } else {
            @Suppress("DEPRECATION")
            vib.vibrate(effect, gameAudioAttrs)
        }
    }

    private fun vibrateTick() {
        val level = hapticsLevel
        if (level <= 0) return
        val now = SystemClock.uptimeMillis()
        val minInterval = when {
            supportsPrimitiveTick || hasAmpControl -> 20L
            level == 1 -> 38L
            level == 3 -> 55L
            else -> 45L
        }
        if (now - lastHapticMs < minInterval) return
        lastHapticMs = now

        if (level == 1 && !supportsPrimitiveTick && supportsEffectTick && hasAmpControl) {
            try {
                if (performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK)) return
            } catch (_: Throwable) {
            }
        }

        val vib = vibrator
        val effect = levelEffects.getOrNull(level)
        if (vib != null && vib.hasVibrator() && effect != null) {
            try {
                vibrateWithEffect(vib, effect)
                return
            } catch (_: Throwable) {
            }
        }

        try {
            performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP)
        } catch (_: Throwable) {
        }
    }

    private fun updateStickFromPointer(px: Float, py: Float) {
        val dx = px - analogOriginX
        val dy = py - analogOriginY
        val dist = hypot(dx, dy)
        val maxPull = stickRadius * ELASTIC_FOLLOW_RATIO
        if (dist > maxPull && dist > 1f) {
            val shift = dist - maxPull
            analogOriginX += (dx / dist) * shift
            analogOriginY += (dy / dist) * shift
        }
        val ndx = px - analogOriginX
        val ndy = py - analogOriginY
        val ndist = hypot(ndx, ndy)
        val clamped = min(ndist, stickRadius)
        if (ndist > 1f) {
            analogKnobX = analogOriginX + (ndx / ndist) * clamped
            analogKnobY = analogOriginY + (ndy / ndist) * clamped
        } else {
            analogKnobX = analogOriginX
            analogKnobY = analogOriginY
        }
        val norm = clamped / stickRadius
        if (norm < STICK_DEADZONE || ndist < 1f) {
            stickLx = ANALOG_CENTER
            stickLy = ANALOG_CENTER
        } else {
            val scaled = ((norm - STICK_DEADZONE) / (1f - STICK_DEADZONE)).coerceIn(0f, 1f)
            val ux = (ndx / ndist) * scaled
            val uy = (ndy / ndist) * scaled
            stickLx = (128f + ux * 127f).roundToInt().coerceIn(0, 255)
            stickLy = (128f + uy * 127f).roundToInt().coerceIn(0, 255)
        }
    }

    override fun onTouchEvent(e: MotionEvent): Boolean {
        val action = e.actionMasked
        val allowAnalog = showIdleStickHint
        var hapticNow = false

        when (action) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val idx = e.actionIndex
                val pid = e.getPointerId(idx)
                val px = e.getX(idx)
                val py = e.getY(idx)
                val hit = hitTestControl(px, py)
                if (allowAnalog && hit == 0 && analogPointerId == -1 && px < viewW * 0.45f) {
                    analogPointerId = pid
                    analogOriginX = px
                    analogOriginY = py
                    analogKnobX = px
                    analogKnobY = py
                    stickLx = ANALOG_CENTER
                    stickLy = ANALOG_CENTER
                    hapticNow = true
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> {
                val idx = e.actionIndex
                val pid = e.getPointerId(idx)
                if (pid == analogPointerId) {
                    analogPointerId = -1
                    stickLx = ANALOG_CENTER
                    stickLy = ANALOG_CENTER
                }
            }
            MotionEvent.ACTION_CANCEL -> {
                analogPointerId = -1
                stickLx = ANALOG_CENTER
                stickLy = ANALOG_CENTER
            }
        }

        val upIdx = if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP) e.actionIndex else -1
        var newMask = 0
        var analogSeen = false

        if (action != MotionEvent.ACTION_CANCEL) {
            for (i in 0 until e.pointerCount) {
                if (i == upIdx) continue
                val pid = e.getPointerId(i)
                val px = e.getX(i)
                val py = e.getY(i)
                if (pid == analogPointerId) {
                    analogSeen = true
                    updateStickFromPointer(px, py)
                } else {
                    newMask = newMask or hitTestControl(px, py)
                }
            }
        }

        if (!analogSeen && analogPointerId != -1) {
            analogPointerId = -1
            stickLx = ANALOG_CENTER
            stickLy = ANALOG_CENTER
        }

        val newlyPressed = newMask and mask.inv()
        if (newlyPressed != 0 || hapticNow) {
            vibrateTick()
        }

        mask = newMask
        GameActivity.safeSetTouchState(mask, stickLx, stickLy, 0)
        invalidate()
        return true
    }

    private fun fadeAlpha(holdMs: Long, fadeMs: Long): Float {
        if (touchLayout == "classic" || sceneKind != SCENE_GAMEPLAY_ACTIVE) return 1f
        val elapsed = SystemClock.uptimeMillis() - gameplayStartMs
        if (elapsed <= holdMs) return 1f
        val fade = elapsed - holdMs
        if (fade >= fadeMs) return 0f
        return 1f - (fade.toFloat() / fadeMs.toFloat())
    }

    private fun gameplayHintAlpha(): Float = fadeAlpha(HINT_HOLD_MS, HINT_FADE_MS)

    private fun analogHintAlpha(): Float = fadeAlpha(ANALOG_HINT_HOLD_MS, ANALOG_HINT_FADE_MS)

    private fun withAlpha(color: Int, factor: Float): Int {
        val a = (Color.alpha(color) * factor).roundToInt().coerceIn(0, 255)
        return Color.argb(a, Color.red(color), Color.green(color), Color.blue(color))
    }

    override fun onDraw(c: Canvas) {
        super.onDraw(c)
        if (viewW <= 0 || viewH <= 0) return
        val u = min(viewW, viewH).toFloat()
        val strokeW = (u * 0.0048f).coerceAtLeast(3f)
        val hintAlpha = gameplayHintAlpha()
        val analogAlpha = analogHintAlpha()

        // Subtle idle 360° analog zone indicator (fades off quickly in active gameplay)
        if (showIdleStickHint && analogPointerId == -1 && analogAlpha > 0.01f) {
            fillPaint.color = withAlpha(palette.stickBg and 0x55FFFFFF, analogAlpha)
            c.drawCircle(idleHintCx, idleHintCy, idleHintRadius, fillPaint)
            strokePaint.color = withAlpha(palette.stickRing and 0x88FFFFFF.toInt(), analogAlpha)
            strokePaint.strokeWidth = strokeW * 0.75f
            c.drawCircle(idleHintCx, idleHintCy, idleHintRadius, strokePaint)
            c.drawCircle(idleHintCx, idleHintCy, idleHintRadius * 0.62f, strokePaint)
            fillPaint.color = withAlpha(palette.stickKnob and 0x99FFFFFF.toInt(), analogAlpha)
            c.drawCircle(idleHintCx, idleHintCy, idleHintRadius * 0.25f, fillPaint)
        }

        // Draw buttons & chord bridges
        for (i in 0 until controls.size) {
            val ctrl = controls[i]
            val down = (mask and ctrl.bit) == ctrl.bit && ctrl.bit != 0
            if (ctrl.shape == ShapeKind.BRIDGE) {
                fillPaint.color = if (down) palette.fillPressed else palette.bridgeFill
                strokePaint.color = palette.bridgeEdge
                strokePaint.strokeWidth = strokeW * 0.6f
                val br = ctrl.radius * 0.42f
                c.drawCircle(ctrl.cx, ctrl.cy, br, fillPaint)
                c.drawCircle(ctrl.cx, ctrl.cy, br, strokePaint)
                continue
            }

            fillPaint.color = when {
                down -> palette.fillPressed
                ctrl.noteTone == NoteTone.BLUE_NOTE -> palette.blueFill
                ctrl.tier == 2 -> palette.fillAccent
                ctrl.tier == 1 -> palette.fillSecondary
                else -> palette.fillPrimary
            }
            strokePaint.color = when {
                down -> palette.edgePressed
                ctrl.noteTone == NoteTone.BLUE_NOTE -> palette.blueEdge
                ctrl.tier > 0 -> palette.edgeAccent
                else -> palette.edgeNormal
            }
            strokePaint.strokeWidth = if (down) strokeW * 1.35f else strokeW
            shadowPaint.color = palette.shadow

            when (ctrl.shape) {
                ShapeKind.ROUND_RECT -> {
                    tmpRect.set(ctrl.rect.left, ctrl.rect.top + strokeW, ctrl.rect.right, ctrl.rect.bottom + strokeW)
                    c.drawRoundRect(tmpRect, ctrl.corner, ctrl.corner, shadowPaint)
                    c.drawRoundRect(ctrl.rect, ctrl.corner, ctrl.corner, fillPaint)
                    c.drawRoundRect(ctrl.rect, ctrl.corner, ctrl.corner, strokePaint)
                }
                ShapeKind.CIRCLE -> {
                    c.drawCircle(ctrl.cx, ctrl.cy + strokeW, ctrl.radius, shadowPaint)
                    c.drawCircle(ctrl.cx, ctrl.cy, ctrl.radius, fillPaint)
                    c.drawCircle(ctrl.cx, ctrl.cy, ctrl.radius, strokePaint)
                }
                ShapeKind.ARC_SECTOR -> {
                    c.save()
                    c.translate(0f, strokeW)
                    c.drawPath(ctrl.path, shadowPaint)
                    c.restore()
                    c.drawPath(ctrl.path, fillPaint)
                    c.drawPath(ctrl.path, strokePaint)
                    if (ctrl.noteTone == NoteTone.LEFT_RED_STRIPE || ctrl.noteTone == NoteTone.RIGHT_BLUE_STRIPE) {
                        val stripeCol = if (ctrl.noteTone == NoteTone.LEFT_RED_STRIPE) {
                            palette.leftRedStripe
                        } else {
                            palette.rightBlueStripe
                        }
                        val stripeR = ctrl.rIn + (ctrl.rOut - ctrl.rIn) * 0.18f
                        tmpRect.set(ctrl.cx - stripeR, ctrl.cy - stripeR, ctrl.cx + stripeR, ctrl.cy + stripeR)
                        strokePaint.color = stripeCol
                        strokePaint.strokeWidth = strokeW * 3.4f
                        c.drawArc(tmpRect, ctrl.aStart + ctrl.aSweep * 0.16f, ctrl.aSweep * 0.68f, false, strokePaint)
                    }
                }
                ShapeKind.BRIDGE -> Unit
            }

            val glyphAlpha = if (ctrl.noteTone != NoteTone.NONE) hintAlpha else 1f
            if (glyphAlpha > 0.01f) {
                drawControlGlyph(c, ctrl, u, down, glyphAlpha)
            }
        }

        if (touchLayout != "classic" && sceneKind == SCENE_GAMEPLAY_ACTIVE && (hintAlpha > 0f || analogAlpha > 0f)) {
            postInvalidateOnAnimation()
        }

        // Active floating 360° dynamic-origin stick
        if (analogPointerId != -1) {
            fillPaint.color = palette.stickBg
            c.drawCircle(analogOriginX, analogOriginY, stickRadius, fillPaint)
            strokePaint.color = palette.stickRing
            strokePaint.strokeWidth = strokeW
            c.drawCircle(analogOriginX, analogOriginY, stickRadius, strokePaint)
            strokePaint.strokeWidth = strokeW * 0.45f
            c.drawCircle(analogOriginX, analogOriginY, stickRadius * 0.66f, strokePaint)

            strokePaint.strokeWidth = strokeW * 0.85f
            c.drawLine(analogOriginX, analogOriginY, analogKnobX, analogKnobY, strokePaint)
            fillPaint.color = palette.stickRing
            c.drawCircle(analogOriginX, analogOriginY, strokeW * 1.4f, fillPaint)

            val kr = stickRadius * 0.34f
            fillPaint.color = palette.stickKnob
            c.drawCircle(analogKnobX, analogKnobY, kr, fillPaint)
            strokePaint.color = palette.ink
            strokePaint.strokeWidth = strokeW * 0.7f
            c.drawCircle(analogKnobX, analogKnobY, kr, strokePaint)
        }
    }

    private fun drawControlGlyph(c: Canvas, ctrl: Control, u: Float, down: Boolean, alphaFactor: Float = 1f) {
        val gcx: Float
        val gcy: Float
        if (ctrl.shape == ShapeKind.ARC_SECTOR) {
            val midDeg = ctrl.aStart + ctrl.aSweep * 0.5f
            val midRad = midDeg * (PI / 180.0)
            val rMid = (ctrl.rIn + ctrl.rOut) * 0.5f
            gcx = ctrl.cx + rMid * cos(midRad).toFloat()
            gcy = ctrl.cy + rMid * sin(midRad).toFloat()
        } else {
            gcx = ctrl.cx
            gcy = if (ctrl.subGlyph != GlyphKind.NONE) ctrl.cy - ctrl.rect.height() * 0.13f else ctrl.cy
        }

        val sz = if (ctrl.shape == ShapeKind.ROUND_RECT && ctrl.subGlyph != GlyphKind.NONE) {
            min(u * 0.032f, ctrl.rect.height() * 0.25f)
        } else {
            u * 0.032f
        }
        val baseInk = when {
            ctrl.noteTone == NoteTone.BLUE_NOTE && !down -> palette.blueDetail
            ctrl.tier > 0 && !down && palette.isLight -> palette.inkAccent
            else -> palette.ink
        }
        val ink = withAlpha(baseInk, alphaFactor)

        when (ctrl.glyph) {
            GlyphKind.ARROW_L -> drawArrow(c, gcx, gcy, sz, 0, ink)
            GlyphKind.ARROW_U -> drawArrow(c, gcx, gcy, sz, 1, ink)
            GlyphKind.ARROW_R -> drawArrow(c, gcx, gcy, sz, 2, ink)
            GlyphKind.ARROW_D -> drawArrow(c, gcx, gcy, sz, 3, ink)
            GlyphKind.FACE_SQ -> drawFaceGlyph(c, gcx, gcy, sz, 2, ink, alphaFactor)
            GlyphKind.FACE_TRI -> drawFaceGlyph(c, gcx, gcy, sz, 3, ink, alphaFactor)
            GlyphKind.FACE_CIR -> drawFaceGlyph(c, gcx, gcy, sz, 1, ink, alphaFactor)
            GlyphKind.FACE_CROSS -> drawFaceGlyph(c, gcx, gcy, sz, 0, ink, alphaFactor)
            GlyphKind.SHOULDER_L -> drawCenteredLabel(c, gcx, gcy, shoulderLabel(false), u * 0.030f, ink)
            GlyphKind.SHOULDER_R -> drawCenteredLabel(c, gcx, gcy, shoulderLabel(true), u * 0.030f, ink)
            GlyphKind.FX_L -> drawCenteredLabel(c, gcx, gcy, "FX ${shoulderLabel(false)}", u * 0.029f, ink)
            GlyphKind.FX_R -> drawCenteredLabel(c, gcx, gcy, "FX ${shoulderLabel(true)}", u * 0.029f, ink)
            GlyphKind.FEVER -> drawCenteredLabel(c, gcx, gcy, "FEVER", u * 0.027f, ink)
            GlyphKind.TAP_BTN -> drawCenteredLabel(c, gcx, gcy, "TAP", u * 0.056f, ink)
            GlyphKind.SELECT_MODE -> drawCenteredLabel(c, gcx, gcy, selectLabel(), u * 0.024f, ink)
            GlyphKind.START_BTN -> drawCenteredLabel(c, gcx, gcy, startLabel(), u * 0.024f, ink)
            GlyphKind.PAUSE_ICON -> {
                val bw = u * 0.011f
                val bh = u * 0.022f
                val gap = u * 0.010f
                glyphFillPaint.color = ink
                c.drawRoundRect(gcx - gap - bw, gcy - bh, gcx - gap, gcy + bh, 3f, 3f, glyphFillPaint)
                c.drawRoundRect(gcx + gap, gcy - bh, gcx + gap + bw, gcy + bh, 3f, 3f, glyphFillPaint)
            }
            else -> Unit
        }

        if (ctrl.subGlyph != GlyphKind.NONE) {
            val subText = when (ctrl.subGlyph) {
                GlyphKind.CONFIRM_SUB -> "OK"
                GlyphKind.BACK_SUB -> "BACK"
                GlyphKind.EQUIP_SUB -> "EQUIP"
                GlyphKind.EFFECT_SUB -> "EFFECT"
                else -> ""
            }
            if (subText.isNotEmpty()) {
                subTextPaint.textSize = min(u * 0.019f, ctrl.rect.height() * 0.19f)
                subTextPaint.color = palette.inkAccent
                val sy = ctrl.cy + ctrl.rect.height() * 0.27f
                val dy = sy - (subTextPaint.ascent() + subTextPaint.descent()) * 0.5f
                c.drawText(subText, ctrl.cx, dy, subTextPaint)
            }
        }
    }

    private fun drawArrow(c: Canvas, cx: Float, cy: Float, r: Float, dir: Int, color: Int) {
        tmpPath.reset()
        when (dir) {
            0 -> { // Left
                tmpPath.moveTo(cx - r, cy)
                tmpPath.lineTo(cx + r * 0.72f, cy - r * 0.85f)
                tmpPath.lineTo(cx + r * 0.72f, cy + r * 0.85f)
            }
            1 -> { // Up
                tmpPath.moveTo(cx, cy - r)
                tmpPath.lineTo(cx - r * 0.85f, cy + r * 0.72f)
                tmpPath.lineTo(cx + r * 0.85f, cy + r * 0.72f)
            }
            2 -> { // Right
                tmpPath.moveTo(cx + r, cy)
                tmpPath.lineTo(cx - r * 0.72f, cy - r * 0.85f)
                tmpPath.lineTo(cx - r * 0.72f, cy + r * 0.85f)
            }
            else -> { // Down
                tmpPath.moveTo(cx, cy + r)
                tmpPath.lineTo(cx - r * 0.85f, cy - r * 0.72f)
                tmpPath.lineTo(cx + r * 0.85f, cy - r * 0.72f)
            }
        }
        tmpPath.close()
        glyphFillPaint.color = color
        c.drawPath(tmpPath, glyphFillPaint)
    }

    /** sym: 0=Cross/A/B, 1=Circle/B/A, 2=Square/X/Y, 3=Triangle/Y/X */
    private fun drawFaceGlyph(c: Canvas, cx: Float, cy: Float, r: Float, sym: Int, defaultInk: Int, alphaFactor: Float = 1f) {
        if (btnStyle == BTN_XBOX || btnStyle == BTN_STEAMDECK || btnStyle == BTN_NINTENDO) {
            val col = if (btnStyle == BTN_XBOX) withAlpha(xboxColor(sym), alphaFactor) else defaultInk
            drawCenteredLabel(c, cx, cy, faceText(sym), r * 1.45f, col)
            return
        }
        if (btnStyle == BTN_KEYBOARD && (sym == 1 || sym == 2)) {
            drawCenteredLabel(c, cx, cy, if (sym == 1) "X" else "A", r * 1.45f, defaultInk)
            return
        }
        glyphStrokePaint.color = defaultInk
        glyphStrokePaint.strokeWidth = (r * 0.19f).coerceAtLeast(3.5f)
        when (sym) {
            0 -> { // Cross
                val s = r * 0.76f
                c.drawLine(cx - s, cy - s, cx + s, cy + s, glyphStrokePaint)
                c.drawLine(cx + s, cy - s, cx - s, cy + s, glyphStrokePaint)
            }
            1 -> { // Circle
                c.drawCircle(cx, cy, r * 0.85f, glyphStrokePaint)
            }
            2 -> { // Square
                val s = r * 0.76f
                c.drawRect(cx - s, cy - s, cx + s, cy + s, glyphStrokePaint)
            }
            else -> { // Triangle
                tmpPath.reset()
                tmpPath.moveTo(cx, cy - r * 0.88f)
                tmpPath.lineTo(cx - r * 0.88f, cy + r * 0.74f)
                tmpPath.lineTo(cx + r * 0.88f, cy + r * 0.74f)
                tmpPath.close()
                c.drawPath(tmpPath, glyphStrokePaint)
            }
        }
    }

    private fun xboxColor(sym: Int): Int = when (sym) {
        0 -> if (palette.isLight) Color.rgb(34, 138, 42) else Color.rgb(108, 198, 76) // A green
        1 -> if (palette.isLight) Color.rgb(196, 42, 42) else Color.rgb(238, 72, 64) // B red
        2 -> if (palette.isLight) Color.rgb(34, 108, 208) else Color.rgb(72, 152, 248) // X blue
        else -> if (palette.isLight) Color.rgb(184, 130, 0) else Color.rgb(242, 194, 48) // Y yellow/amber
    }

    private fun faceText(sym: Int): String = when (btnStyle) {
        BTN_XBOX, BTN_STEAMDECK -> when (sym) {
            0 -> "A"
            1 -> "B"
            2 -> "X"
            else -> "Y"
        }
        BTN_NINTENDO -> when (sym) {
            0 -> "B"
            1 -> "A"
            2 -> "Y"
            else -> "X"
        }
        else -> when (sym) {
            0 -> "✕"
            1 -> "○"
            2 -> "□"
            else -> "△"
        }
    }

    private fun shoulderLabel(right: Boolean): String = when (btnStyle) {
        BTN_XBOX -> if (right) "RB" else "LB"
        BTN_STEAMDECK -> if (right) "R1" else "L1"
        else -> if (right) "R" else "L"
    }

    private fun selectLabel(): String = when (btnStyle) {
        BTN_XBOX, BTN_STEAMDECK -> "VIEW"
        BTN_NINTENDO -> "-"
        else -> "SELECT"
    }

    private fun startLabel(): String = when (btnStyle) {
        BTN_XBOX, BTN_STEAMDECK -> "MENU"
        BTN_NINTENDO -> "+"
        else -> "START"
    }

    private fun drawCenteredLabel(c: Canvas, cx: Float, cy: Float, text: String, sizePx: Float, color: Int) {
        textPaint.textSize = sizePx
        textPaint.color = color
        val ty = cy - (textPaint.ascent() + textPaint.descent()) * 0.5f
        c.drawText(text, cx, ty, textPaint)
    }
}
