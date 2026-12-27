package com.aerotune.pocket.jni

import com.aerotune.pocket.model.AeroScopeEvaluation
import com.aerotune.pocket.model.AeroScopeFinding
import com.aerotune.pocket.model.AeroScopeLogEntry
import com.aerotune.pocket.model.AxisMetrics
import com.aerotune.pocket.model.AxisPid
import com.aerotune.pocket.model.BlackboxAnalysisResult
import com.aerotune.pocket.model.FlightControllerInfo
import com.aerotune.pocket.model.FlightStyle
import com.aerotune.pocket.model.FusedPrescription
import com.aerotune.pocket.model.MotorTempState
import com.aerotune.pocket.model.PilotFeel
import com.aerotune.pocket.model.PrescriptionChangeItem
import com.aerotune.pocket.model.SafetyBannerItem
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.util.Locale

object AeroTuneNative {
    init {
        System.loadLibrary("pocket_aerotune")
    }

    // MSP Command Constants (aligned with msp_protocol.h)
    const val MSP_API_VERSION = 1
    const val MSP_FC_VARIANT = 2
    const val MSP_FC_VERSION = 3
    const val MSP_NAME = 10
    const val MSP_DATAFLASH_SUMMARY = 70
    const val MSP_DATAFLASH_READ = 71
    const val MSP_DATAFLASH_ERASE = 72
    const val MSP_STATUS = 101
    const val MSP_PID = 112
    const val MSP_SET_PID = 202
    const val MSP_EEPROM_WRITE = 250

    external fun nativeCreateAnalyzer(): Long
    external fun nativeDestroyAnalyzer(handle: Long)
    external fun nativeResetAnalyzer(handle: Long)
    external fun nativeFeedChunk(handle: Long, data: ByteArray, offset: Int, length: Int)
    external fun nativeGetValidFrameCount(handle: Long): Int
    external fun nativeFinalizeAndGetMetrics(handle: Long, outFloats: FloatArray, outInts: IntArray)

    fun isZhHantLocale(): Boolean {
        val loc = Locale.getDefault()
        if (!loc.language.equals("zh", ignoreCase = true)) return false
        val script = loc.script
        if (script.equals("Hant", ignoreCase = true)) return true
        if (script.equals("Hans", ignoreCase = true)) return false
        val country = loc.country.uppercase(Locale.US)
        return country in setOf("TW", "HK", "MO")
    }

    external fun nativeRunAeroScopeAnalysis(
        handle: Long,
        bblPath: String,
        displayName: String,
        requestedLogIndex: Int,
        htmlOutPath: String,
        isZhHant: Boolean
    ): ByteArray

    external fun nativeComputeFusedPrescription(
        handle: Long,
        fallbackNoiseDb: Float,
        fallbackOvershootPct: Float,
        flightStyle: Int,
        pilotFeel: Int,
        motorTemp: Int,
        livePids: IntArray,
        isFcConnected: Boolean,
        isZhHant: Boolean
    ): ByteArray

    external fun nativeComputePrescription(
        metricsFloats: FloatArray,
        flightStyle: Int,
        pilotFeel: Int,
        motorTemp: Int,
        currentPids: IntArray,
        outProposedPids: IntArray
    )

    external fun nativeBuildMspV1Packet(cmd: Int, payload: ByteArray?): ByteArray
    external fun nativeBuildMspV2Packet(cmd: Int, payload: ByteArray?): ByteArray
    external fun nativeCrc8DvbS2(crc: Int, value: Int): Int
    external fun nativeSanitizeCraftName(payload: ByteArray?): String

    fun finalizeToModel(handle: Long): BlackboxAnalysisResult {
        val f = FloatArray(16)
        val i = IntArray(9)
        nativeFinalizeAndGetMetrics(handle, f, i)
        return BlackboxAnalysisResult(
            maxRateDegSec = f[0],
            stepOvershootPct = f[1],
            trackingDelayMs = f[2],
            propwashEnergyDb = f[3],
            motorNoiseHighDb = f[4],
            roll = AxisMetrics(
                maxRateDegSec = f[5],
                stepOvershootPct = f[6],
                trackingDelayMs = f[7],
                propwashEnergyDb = f[8],
                motorNoiseHighDb = f[9],
                stepEventCount = i[7]
            ),
            pitch = AxisMetrics(
                maxRateDegSec = f[10],
                stepOvershootPct = f[11],
                trackingDelayMs = f[12],
                propwashEnergyDb = f[13],
                motorNoiseHighDb = f[14],
                stepEventCount = i[8]
            ),
            sampleRateHz = f[15],
            validFrameCount = i[0],
            corruptFrameDrops = i[1],
            impactEventCount = i[2],
            headerParsed = i[3] != 0,
            simplifiedPidsMode = i[4],
            dMinRoll = i[5],
            dMinPitch = i[6],
            hasSession = i[0] > 0 || i[3] != 0
        )
    }

    fun runAeroScopeEvaluation(
        handle: Long,
        bblFile: File,
        displayFileName: String,
        requestedLogIndex: Int,
        htmlOutFile: File
    ): AeroScopeEvaluation? {
        val utf8Bytes = nativeRunAeroScopeAnalysis(
            handle = handle,
            bblPath = bblFile.absolutePath,
            displayName = displayFileName,
            requestedLogIndex = requestedLogIndex,
            htmlOutPath = htmlOutFile.absolutePath,
            isZhHant = isZhHantLocale()
        )
        val jsonStr = String(utf8Bytes, Charsets.UTF_8)
        val root = JSONObject(jsonStr)
        if (!root.optBoolean("ok", false)) {
            return null
        }

        val logsArr = root.optJSONArray("logs") ?: JSONArray()
        val logs = buildList {
            for (idx in 0 until logsArr.length()) {
                val o = logsArr.getJSONObject(idx)
                add(
                    AeroScopeLogEntry(
                        logIndex = o.optInt("logIndex", idx + 1),
                        valid = o.optBoolean("valid", false),
                        craftName = o.optString("craftName", "Unknown"),
                        frameCount = o.optInt("frameCount", 0),
                        activeFrames = o.optInt("activeFrames", 0),
                        durationSec = o.optDouble("durationSec", 0.0).toFloat(),
                        sampleRateHz = o.optDouble("sampleRateHz", 0.0).toFloat(),
                        skipReason = o.optString("skipReason", "")
                    )
                )
            }
        }

        val findingsArr = root.optJSONArray("findings") ?: JSONArray()
        val findings = buildList {
            for (idx in 0 until findingsArr.length()) {
                val o = findingsArr.getJSONObject(idx)
                add(
                    AeroScopeFinding(
                        category = o.optString("category"),
                        severity = o.optString("severity", "Info"),
                        title = o.optString("title"),
                        evidence = o.optString("evidence"),
                        recommendation = o.optString("recommendation")
                    )
                )
            }
        }

        val cliArr = root.optJSONArray("cliChanges") ?: JSONArray()
        val cliChanges = parseChangeItems(cliArr)

        val nextArr = root.optJSONArray("nextRoundItems") ?: JSONArray()
        val nextItems = buildList {
            for (idx in 0 until nextArr.length()) {
                add(nextArr.optString(idx))
            }
        }

        val htmlWritten = root.optBoolean("htmlWritten", false) && htmlOutFile.exists()

        return AeroScopeEvaluation(
            sourceBblFile = bblFile,
            displayFileName = displayFileName,
            htmlReportFile = if (htmlWritten) htmlOutFile else null,
            elapsedMs = root.optDouble("elapsedMs", 0.0).toFloat(),
            selectedLogIndex = root.optInt("selectedLogIndex", 1),
            bestLogIndex = root.optInt("bestLogIndex", 1),
            logs = logs,
            craftName = root.optString("craftName", "Unknown"),
            firmware = root.optString("firmware", "Unknown"),
            board = root.optString("board", "Unknown"),
            craftClass = root.optString("craftClass", "Large"),
            craftClassLowConf = root.optBoolean("craftClassLowConf", false),
            sampleRateHz = root.optDouble("sampleRateHz", 1000.0).toFloat(),
            frameCount = root.optInt("frameCount", 0),
            syncErrorPct = root.optDouble("syncErrorPct", 0.0).toFloat(),
            activeFlightSec = root.optDouble("activeFlightSec", 0.0).toFloat(),
            inAirSpanSec = root.optDouble("inAirSpanSec", 0.0).toFloat(),
            totalDurationSec = root.optDouble("totalDurationSec", 0.0).toFloat(),
            impactCount = root.optInt("impactCount", 0),
            healthScore = root.optInt("healthScore", 0),
            overallGrade = root.optString("overallGrade", ""),
            mechanicalSevere = root.optBoolean("mechanicalSevere", false),
            needsSliderApply = root.optBoolean("needsSliderApply", false),
            cliSuppressedReason = root.optString("cliSuppressedReason", ""),
            summaryText = root.optString("summaryText", ""),
            cliScript = root.optString("cliScript", ""),
            compactJson = root.optString("compactJson", ""),
            hasErpm = root.optBoolean("hasErpm", false),
            median1PHz = root.optDouble("median1PHz", 0.0).toFloat(),
            min1PP10Hz = root.optDouble("min1PP10Hz", 0.0).toFloat(),
            max1PP90Hz = root.optDouble("max1PP90Hz", 0.0).toFloat(),
            evalFreqHz = root.optDouble("evalFreqHz", 40.0).toFloat(),
            lowThrDelayMs = root.optDouble("lowThrDelayMs", 0.0).toFloat(),
            midThrDelayMs = root.optDouble("midThrDelayMs", 0.0).toFloat(),
            highThrDelayMs = root.optDouble("highThrDelayMs", 0.0).toFloat(),
            lowThrDtermMs = root.optDouble("lowThrDtermMs", 0.0).toFloat(),
            maxMotorHfPct = root.optDouble("maxMotorHfPct", 0.0).toFloat(),
            dominantVibSource = root.optString("dominantVibSource", "N/A"),
            suspectMotorNote = root.optString("suspectMotorNote", ""),
            rollStepGrade = root.optString("rollStepGrade", "Invalid"),
            pitchStepGrade = root.optString("pitchStepGrade", "Invalid"),
            rollOsPct = root.optDouble("rollOsPct", 0.0).toFloat(),
            rollOs0Pct = root.optDouble("rollOs0Pct", 0.0).toFloat(),
            pitchOsPct = root.optDouble("pitchOsPct", 0.0).toFloat(),
            pitchOs0Pct = root.optDouble("pitchOs0Pct", 0.0).toFloat(),
            findings = findings,
            cliChanges = cliChanges,
            nextRoundItems = nextItems
        )
    }

    fun computeFusedPrescription(
        handle: Long,
        streamAnalysis: BlackboxAnalysisResult,
        style: FlightStyle,
        feel: PilotFeel,
        motorTemp: MotorTempState,
        currentFc: FlightControllerInfo,
        isFcConnected: Boolean
    ): FusedPrescription {
        val fallbackNoise = if (streamAnalysis.hasSession) streamAnalysis.motorNoiseHighDb else 28.0f
        val fallbackOs = if (streamAnalysis.hasSession) streamAnalysis.stepOvershootPct else 18.5f
        val livePids = intArrayOf(
            currentFc.roll.p, currentFc.roll.i, currentFc.roll.d,
            currentFc.pitch.p, currentFc.pitch.i, currentFc.pitch.d,
            currentFc.yaw.p, currentFc.yaw.i, currentFc.yaw.d
        )

        val utf8Bytes = nativeComputeFusedPrescription(
            handle = handle,
            fallbackNoiseDb = fallbackNoise,
            fallbackOvershootPct = fallbackOs,
            flightStyle = style.nativeCode,
            pilotFeel = feel.nativeCode,
            motorTemp = motorTemp.nativeCode,
            livePids = livePids,
            isFcConnected = isFcConnected,
            isZhHant = isZhHantLocale()
        )

        val root = JSONObject(String(utf8Bytes, Charsets.UTF_8))
        val curR = root.optJSONArray("curRoll")
        val curP = root.optJSONArray("curPitch")
        val curY = root.optJSONArray("curYaw")
        val newR = root.optJSONArray("newRoll")
        val newP = root.optJSONArray("newPitch")
        val newY = root.optJSONArray("newYaw")
        val curDm = root.optJSONArray("curDMin")
        val newDm = root.optJSONArray("newDMin")

        val bannersArr = root.optJSONArray("safetyBanners") ?: JSONArray()
        val banners = buildList {
            for (idx in 0 until bannersArr.length()) {
                val obj = bannersArr.optJSONObject(idx)
                if (obj != null) {
                    add(
                        SafetyBannerItem(
                            text = obj.optString("text", ""),
                            isDanger = obj.optBoolean("isDanger", false)
                        )
                    )
                } else {
                    val text = bannersArr.optString(idx, "")
                    if (text.isNotEmpty()) {
                        add(SafetyBannerItem(text = text, isDanger = false))
                    }
                }
            }
        }

        return FusedPrescription(
            hardwareGateBlocked = root.optBoolean("hardwareGateBlocked", false),
            hardwareGateMessage = root.optString("hardwareGateMessage", ""),
            slidersEnabled = root.optBoolean("slidersEnabled", false),
            usesDMax = root.optBoolean("usesDMax", false),
            needsSliderApply = root.optBoolean("needsSliderApply", false),
            canUsePureMspPid = root.optBoolean("canUsePureMspPid", false),
            rootCauseTitle = root.optString("rootCauseTitle", ""),
            rootCauseDetail = root.optString("rootCauseDetail", ""),
            pilotFeelHint = root.optString("pilotFeelHint", ""),
            curRoll = parsePidTriplet(curR, currentFc.roll),
            curPitch = parsePidTriplet(curP, currentFc.pitch),
            curYaw = parsePidTriplet(curY, currentFc.yaw),
            newRoll = parsePidTriplet(newR, currentFc.roll),
            newPitch = parsePidTriplet(newP, currentFc.pitch),
            newYaw = parsePidTriplet(newY, currentFc.yaw),
            curDMinRoll = curDm?.optInt(0, 0) ?: 0,
            curDMinPitch = curDm?.optInt(1, 0) ?: 0,
            newDMinRoll = newDm?.optInt(0, 0) ?: 0,
            newDMinPitch = newDm?.optInt(1, 0) ?: 0,
            primaryItems = parseChangeItems(root.optJSONArray("primaryItems") ?: JSONArray()),
            optionalItems = parseChangeItems(root.optJSONArray("optionalItems") ?: JSONArray()),
            safetyBanners = banners
        )
    }

    private fun parsePidTriplet(arr: JSONArray?, fallback: AxisPid): AxisPid {
        if (arr == null || arr.length() < 3) return fallback
        return fallback.copy(
            p = arr.optInt(0, fallback.p),
            i = arr.optInt(1, fallback.i),
            d = arr.optInt(2, fallback.d)
        )
    }

    private fun parseChangeItems(arr: JSONArray): List<PrescriptionChangeItem> {
        return buildList {
            for (idx in 0 until arr.length()) {
                val o = arr.getJSONObject(idx)
                add(
                    PrescriptionChangeItem(
                        parameter = o.optString("parameter"),
                        currentValue = o.optString("currentValue"),
                        suggestedValue = o.optString("suggestedValue"),
                        reason = o.optString("reason"),
                        needsSliderApply = o.optBoolean("needsSliderApply", false)
                    )
                )
            }
        }
    }
}
