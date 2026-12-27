package com.aerotune.pocket.model

import android.content.Context
import androidx.annotation.StringRes
import java.io.File

sealed interface UiText {
    data class Resource(
        @StringRes val resId: Int,
        val args: List<Any> = emptyList()
    ) : UiText

    fun asString(context: Context): String {
        return when (this) {
            is Resource -> {
                if (args.isEmpty()) {
                    context.getString(resId)
                } else {
                    context.getString(resId, *args.toTypedArray())
                }
            }
        }
    }
}

data class AxisPid(
    val p: Int,
    val i: Int,
    val d: Int,
    val f: Int = 120
)

data class FlightControllerInfo(
    val connected: Boolean = false,
    val variant: String = "BTFL",
    val verMajor: Int = 4,
    val verMinor: Int = 5,
    val verPatch: Int = 0,
    val roll: AxisPid = AxisPid(45, 80, 40, 120),
    val pitch: AxisPid = AxisPid(47, 84, 46, 125),
    val yaw: AxisPid = AxisPid(45, 80, 0, 120),
    val flashTotalBytes: Long = 16L * 1024L * 1024L,
    val flashUsedBytes: Long = 0L,
    val flashReady: Boolean = false,
    val activePidProfile: Int = 0, // 0-based (0 = Profile #1 .. 3 = Profile #4)
    val craftName: String = "BBL",
    val usbDeviceSummary: String = ""
)

data class AxisMetrics(
    val maxRateDegSec: Float = 0f,
    val stepOvershootPct: Float = 0f,
    val trackingDelayMs: Float = 0f,
    val propwashEnergyDb: Float = 0f,
    val motorNoiseHighDb: Float = 0f,
    val stepEventCount: Int = 0
)

data class BlackboxAnalysisResult(
    val maxRateDegSec: Float = 0f,
    val stepOvershootPct: Float = 0f,
    val trackingDelayMs: Float = 0f,
    val propwashEnergyDb: Float = 0f,
    val motorNoiseHighDb: Float = 0f,
    val roll: AxisMetrics = AxisMetrics(),
    val pitch: AxisMetrics = AxisMetrics(),
    val validFrameCount: Int = 0,
    val corruptFrameDrops: Int = 0,
    val impactEventCount: Int = 0,
    val sampleRateHz: Float = 1000f,
    val headerParsed: Boolean = false,
    val simplifiedPidsMode: Int = 0,
    val dMinRoll: Int = 0,
    val dMinPitch: Int = 0,
    val hasSession: Boolean = false
) {
    val isSimplifiedPidsEnabled: Boolean
        get() = simplifiedPidsMode != 0

    val isHighMotorNoiseLocked: Boolean
        get() = motorNoiseHighDb >= 45.0f

    companion object {
        fun baselinePreview(): BlackboxAnalysisResult = BlackboxAnalysisResult(hasSession = false)
    }
}

// =============================================================================
// AeroScope V2 Evaluation & Unified Fusion Models
// =============================================================================

data class AeroScopeLogEntry(
    val logIndex: Int,
    val valid: Boolean,
    val craftName: String,
    val frameCount: Int,
    val activeFrames: Int,
    val durationSec: Float,
    val sampleRateHz: Float,
    val skipReason: String
)

data class AeroScopeFinding(
    val category: String,
    val severity: String, // "Pass", "Info", "Warn", "Critical"
    val title: String,
    val evidence: String,
    val recommendation: String
)

data class PrescriptionChangeItem(
    val parameter: String,
    val currentValue: String,
    val suggestedValue: String,
    val reason: String,
    val needsSliderApply: Boolean = false
)

data class AeroScopeEvaluation(
    val sourceBblFile: File,
    val displayFileName: String,
    val htmlReportFile: File?,
    val elapsedMs: Float,
    val selectedLogIndex: Int,
    val bestLogIndex: Int,
    val logs: List<AeroScopeLogEntry>,
    val craftName: String,
    val firmware: String,
    val board: String,
    val craftClass: String,
    val craftClassLowConf: Boolean,
    val sampleRateHz: Float,
    val frameCount: Int,
    val syncErrorPct: Float,
    val activeFlightSec: Float,
    val inAirSpanSec: Float,
    val totalDurationSec: Float,
    val impactCount: Int,
    val healthScore: Int,
    val overallGrade: String,
    val mechanicalSevere: Boolean,
    val needsSliderApply: Boolean,
    val cliSuppressedReason: String,
    val summaryText: String,
    val cliScript: String,
    val compactJson: String,
    val hasErpm: Boolean,
    val median1PHz: Float,
    val min1PP10Hz: Float,
    val max1PP90Hz: Float,
    val evalFreqHz: Float,
    val lowThrDelayMs: Float,
    val midThrDelayMs: Float,
    val highThrDelayMs: Float,
    val lowThrDtermMs: Float,
    val maxMotorHfPct: Float,
    val dominantVibSource: String,
    val suspectMotorNote: String,
    val rollStepGrade: String,
    val pitchStepGrade: String,
    val rollOsPct: Float,
    val rollOs0Pct: Float,
    val pitchOsPct: Float,
    val pitchOs0Pct: Float,
    val findings: List<AeroScopeFinding>,
    val cliChanges: List<PrescriptionChangeItem>,
    val nextRoundItems: List<String>
)

data class SafetyBannerItem(
    val text: String,
    val isDanger: Boolean = false
)

data class FusedPrescription(
    val hardwareGateBlocked: Boolean = false,
    val hardwareGateMessage: String = "",
    val slidersEnabled: Boolean = false,
    val usesDMax: Boolean = false,
    val needsSliderApply: Boolean = false,
    val canUsePureMspPid: Boolean = true,
    val rootCauseTitle: String = "",
    val rootCauseDetail: String = "",
    val pilotFeelHint: String = "",
    val curRoll: AxisPid = AxisPid(45, 80, 40),
    val curPitch: AxisPid = AxisPid(47, 84, 46),
    val curYaw: AxisPid = AxisPid(45, 80, 0),
    val newRoll: AxisPid = AxisPid(45, 80, 40),
    val newPitch: AxisPid = AxisPid(47, 84, 46),
    val newYaw: AxisPid = AxisPid(45, 80, 0),
    val curDMinRoll: Int = 0,
    val curDMinPitch: Int = 0,
    val newDMinRoll: Int = 0,
    val newDMinPitch: Int = 0,
    val primaryItems: List<PrescriptionChangeItem> = emptyList(),
    val optionalItems: List<PrescriptionChangeItem> = emptyList(),
    val safetyBanners: List<SafetyBannerItem> = emptyList()
) {
    fun activeMergedItems(checkedOptionalParams: Set<String>): List<PrescriptionChangeItem> {
        if (hardwareGateBlocked) return emptyList()
        val extras = optionalItems.filter { it.parameter in checkedOptionalParams }
        return primaryItems + extras
    }

    fun requiresSliderApply(checkedOptionalParams: Set<String>): Boolean {
        return needsSliderApply || activeMergedItems(checkedOptionalParams).any {
            it.needsSliderApply || it.parameter.startsWith("simplified_")
        }
    }

    fun canExecuteViaPureMsp(checkedOptionalParams: Set<String>): Boolean {
        if (hardwareGateBlocked || slidersEnabled) return false
        val items = activeMergedItems(checkedOptionalParams)
        if (items.isEmpty()) return false
        val rawPidKeys = setOf("p_roll", "i_roll", "d_roll", "p_pitch", "i_pitch", "d_pitch")
        return canUsePureMspPid && items.all { it.parameter in rawPidKeys }
    }

    fun buildMergedCliPreview(activeProfileIndex: Int, checkedOptionalParams: Set<String>): String {
        val items = activeMergedItems(checkedOptionalParams)
        if (hardwareGateBlocked) {
            return "# Hardware vibration gate active — fix mechanical issue before tuning.\n"
        }
        if (items.isEmpty()) {
            return "# No parameter changes selected.\n"
        }
        val sb = StringBuilder()
        sb.append("# Pocket AeroTune x AeroScope V2 Fused Prescription\n")
        sb.append("profile ").append(activeProfileIndex).append('\n')
        for (item in items) {
            sb.append("set ").append(item.parameter).append(" = ").append(item.suggestedValue).append('\n')
        }
        if (requiresSliderApply(checkedOptionalParams)) {
            sb.append("simplified_tuning apply\n")
        }
        sb.append("save\n")
        return sb.toString()
    }
}

enum class ReportTab {
    SUMMARY,
    CHARTS
}

enum class FlightStyle(val nativeCode: Int) {
    CRUISE_GENTLE(0),
    FREESTYLE_HARD(1)
}

enum class PilotFeel(val nativeCode: Int) {
    BOUNCE_BACK(0),
    SLOPPY_DELAY(1),
    PROPWASH_BAD(2),
    LOCKED_IN(3)
}

enum class MotorTempState(val nativeCode: Int) {
    COOL_WARM(0),
    HOT_LOCKED(1)
}

enum class WizardStep {
    STEP_1_METRICS,
    STEP_1D_REPORT,
    STEP_2_FLIGHT_STYLE,
    STEP_3_PILOT_FEEL,
    STEP_4_MOTOR_TEMP,
    STEP_5_PRESCRIPTION
}

data class SavedBblEntry(
    val fileName: String,
    val internalFile: File,
    val sizeBytes: Long,
    val lastModifiedMillis: Long
)

data class TransferProgressState(
    val isFromUsb: Boolean,
    val protocolLabel: String = "MSPv2-4K",
    val currentBytes: Long = 0L,
    val totalBytes: Long = 0L,
    val speedKbps: Float = 0f,
    val validFramesSoFar: Int = 0
) {
    val progressFraction: Float
        get() = if (totalBytes > 0L) {
            (currentBytes.toFloat() / totalBytes.toFloat()).coerceIn(0f, 1f)
        } else {
            0f
        }

    val progressPercent: Int
        get() = (progressFraction * 100f).toInt().coerceIn(0, 100)
}

data class EraseDialogState(
    val fromHome: Boolean,
    val savedFileName: String = "",
    val lastDownloadSpeedKbps: Float = 0f,
    val autoOpenReportOnDismiss: Boolean = false,
    val isErasing: Boolean = false,
    val isEraseCompleted: Boolean = false,
    val elapsedSec: Int = 0,
    val flashReadyObserved: Boolean = false
)
