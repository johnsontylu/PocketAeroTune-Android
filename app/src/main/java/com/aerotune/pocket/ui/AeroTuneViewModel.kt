package com.aerotune.pocket.ui

import android.app.Application
import android.content.Context
import android.net.Uri
import android.os.SystemClock
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.aerotune.pocket.BuildConfig
import com.aerotune.pocket.R
import com.aerotune.pocket.data.BblStorageRepository
import com.aerotune.pocket.data.DiagnosticLogger
import com.aerotune.pocket.jni.AeroTuneNative
import com.aerotune.pocket.model.AeroScopeEvaluation
import com.aerotune.pocket.model.BlackboxAnalysisResult
import com.aerotune.pocket.model.EraseDialogState
import com.aerotune.pocket.model.FlightControllerInfo
import com.aerotune.pocket.model.FlightStyle
import com.aerotune.pocket.model.FusedPrescription
import com.aerotune.pocket.model.MotorTempState
import com.aerotune.pocket.model.PilotFeel
import com.aerotune.pocket.model.ReportTab
import com.aerotune.pocket.model.SavedBblEntry
import com.aerotune.pocket.model.TransferProgressState
import com.aerotune.pocket.model.UiText
import com.aerotune.pocket.model.WizardStep
import com.aerotune.pocket.ui.components.FormatUtils
import com.aerotune.pocket.usb.FcUsbSerialManager
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.BufferedInputStream
import java.io.BufferedOutputStream
import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.io.InputStream
import kotlin.math.max

data class AeroTuneUiState(
    val currentStep: WizardStep = WizardStep.STEP_1_METRICS,
    val reportTab: ReportTab = ReportTab.SUMMARY,
    val fcCurrent: FlightControllerInfo = FlightControllerInfo(),
    val analysis: BlackboxAnalysisResult = BlackboxAnalysisResult.baselinePreview(),
    val aeroScopeReport: AeroScopeEvaluation? = null,
    val fusedPrescription: FusedPrescription = FusedPrescription(),
    val checkedOptionalParams: Set<String> = emptySet(),
    val activeSourceLabel: String = "",
    val selectedStyle: FlightStyle = FlightStyle.FREESTYLE_HARD,
    val selectedFeel: PilotFeel = PilotFeel.BOUNCE_BACK,
    val selectedTemp: MotorTempState = MotorTempState.COOL_WARM,
    val isUsbConnected: Boolean = false,
    val isUsbCandidatePresent: Boolean = false,
    val isBusy: Boolean = false,
    val transferProgress: TransferProgressState? = null,
    val eraseDialog: EraseDialogState? = null,
    val showBblPicker: Boolean = false,
    val savedBackups: List<SavedBblEntry> = emptyList(),
    val showLogsDialog: Boolean = false,
    val showAboutDialog: Boolean = false
)

class AeroTuneViewModel(application: Application) : AndroidViewModel(application) {

    val logger = DiagnosticLogger()
    private val storageRepo = BblStorageRepository(application.applicationContext, logger)
    private val usbSerial = FcUsbSerialManager(application.applicationContext, logger)

    private var analyzerHandle: Long = AeroTuneNative.nativeCreateAnalyzer()

    private val _uiState = MutableStateFlow(AeroTuneUiState())
    val uiState: StateFlow<AeroTuneUiState> = _uiState.asStateFlow()

    val diagnosticLogs: StateFlow<List<String>> = logger.logs

    private val _snackbarEvents = MutableSharedFlow<UiText>(extraBufferCapacity = 8)
    val snackbarEvents: SharedFlow<UiText> = _snackbarEvents.asSharedFlow()

    init {
        logger.log(
            "APP",
            "Pocket AeroTune v${BuildConfig.VERSION_NAME} (${BuildConfig.VERSION_CODE}) x AeroScope V2 engine initialized."
        )
        usbSerial.startMonitoring()
        refreshSavedBackups()
        recomputeFusedPrescription(resetOptionalSelection = true)

        viewModelScope.launch {
            usbSerial.isPortConnected.collect { connected ->
                _uiState.update { state ->
                    state.copy(
                        isUsbConnected = connected,
                        fcCurrent = state.fcCurrent.copy(connected = connected)
                    )
                }
                recomputeFusedPrescription(resetOptionalSelection = false)
            }
        }

        viewModelScope.launch {
            usbSerial.usbCandidatePresent.collect { present ->
                _uiState.update { it.copy(isUsbCandidatePresent = present) }
            }
        }
    }

    override fun onCleared() {
        usbSerial.stopMonitoring()
        if (analyzerHandle != 0L) {
            AeroTuneNative.nativeDestroyAnalyzer(analyzerHandle)
            analyzerHandle = 0L
        }
        super.onCleared()
    }

    fun refreshUsbPresence() {
        usbSerial.refreshCandidatePresence()
    }

    private fun refreshSavedBackups() {
        viewModelScope.launch(Dispatchers.IO) {
            val items = storageRepo.listSavedBackups()
            _uiState.update { it.copy(savedBackups = items) }
        }
    }

    private fun recomputeFusedPrescription(resetOptionalSelection: Boolean) {
        if (analyzerHandle == 0L) return
        _uiState.update { state ->
            val fused = AeroTuneNative.computeFusedPrescription(
                handle = analyzerHandle,
                streamAnalysis = state.analysis,
                style = state.selectedStyle,
                feel = state.selectedFeel,
                motorTemp = state.selectedTemp,
                currentFc = state.fcCurrent,
                isFcConnected = state.isUsbConnected
            )
            val nextChecked = if (resetOptionalSelection) {
                // Default check high-value orthogonal safety/notch items
                fused.optionalItems.map { it.parameter }.toSet()
            } else {
                val validKeys = fused.optionalItems.map { it.parameter }.toSet()
                state.checkedOptionalParams.intersect(validKeys)
            }
            state.copy(
                fusedPrescription = fused,
                checkedOptionalParams = nextChecked
            )
        }
    }

    fun onToggleOptionalParam(paramName: String) {
        _uiState.update { state ->
            val cur = state.checkedOptionalParams.toMutableSet()
            if (paramName in cur) cur.remove(paramName) else cur.add(paramName)
            state.copy(checkedOptionalParams = cur)
        }
    }

    // =========================================================================
    // AeroScope V2 Evaluation Runner & Multi-Log Switching
    // =========================================================================

    private suspend fun runAeroScopeOnFile(
        bblFile: File,
        displayName: String,
        requestedLogIndex: Int
    ): AeroScopeEvaluation? = withContext(Dispatchers.IO) {
        val htmlTarget = storageRepo.prepareHtmlReportFile(
            displayBblName = displayName,
            logIndex = if (requestedLogIndex > 0) requestedLogIndex else 1
        )
        val eval = AeroTuneNative.runAeroScopeEvaluation(
            handle = analyzerHandle,
            bblFile = bblFile,
            displayFileName = displayName,
            requestedLogIndex = requestedLogIndex,
            htmlOutFile = htmlTarget
        )
        if (eval != null && eval.htmlReportFile != null) {
            // Rename if bestLogIndex > 1 when requestedLogIndex was 0 (auto-pick)
            val finalHtmlFile = if (requestedLogIndex <= 0 && eval.selectedLogIndex > 1) {
                val properTarget = storageRepo.prepareHtmlReportFile(displayName, eval.selectedLogIndex)
                if (properTarget != htmlTarget) {
                    if (properTarget.exists()) properTarget.delete()
                    htmlTarget.renameTo(properTarget)
                    properTarget
                } else {
                    htmlTarget
                }
            } else {
                htmlTarget
            }
            storageRepo.exportHtmlReportToPublicDownloads(finalHtmlFile)
            logger.log(
                "AEROSCOPE",
                "${eval.summaryText} (Log #${eval.selectedLogIndex}/${eval.logs.size}, ${eval.elapsedMs.toInt()}ms)"
            )
            return@withContext eval.copy(htmlReportFile = finalHtmlFile)
        }
        eval
    }

    fun onSwitchAeroScopeLogIndex(targetLogIndex: Int) {
        val curReport = _uiState.value.aeroScopeReport ?: return
        if (_uiState.value.isBusy || targetLogIndex == curReport.selectedLogIndex) return

        viewModelScope.launch {
            _uiState.update {
                it.copy(
                    isBusy = true,
                    transferProgress = TransferProgressState(isFromUsb = false, protocolLabel = "Log #$targetLogIndex")
                )
            }
            try {
                val updatedReport = runAeroScopeOnFile(
                    bblFile = curReport.sourceBblFile,
                    displayName = curReport.displayFileName,
                    requestedLogIndex = targetLogIndex
                )
                if (updatedReport != null) {
                    _uiState.update { it.copy(aeroScopeReport = updatedReport) }
                    recomputeFusedPrescription(resetOptionalSelection = true)
                }
            } finally {
                _uiState.update { it.copy(isBusy = false, transferProgress = null) }
            }
        }
    }

    fun onSelectReportTab(tab: ReportTab) {
        _uiState.update { it.copy(reportTab = tab) }
    }

    fun onOpenReportScreen() {
        if (_uiState.value.aeroScopeReport != null) {
            _uiState.update { it.copy(currentStep = WizardStep.STEP_1D_REPORT) }
        }
    }

    fun getReportHtmlShareUri(): Uri? {
        val file = _uiState.value.aeroScopeReport?.htmlReportFile ?: return null
        if (!file.exists()) return null
        return storageRepo.getFileShareUri(file)
    }

    // =========================================================================
    // USB Connection & Step 1 Operations
    // =========================================================================

    fun onQuickSyncFcClicked() {
        if (_uiState.value.isBusy) return
        viewModelScope.launch {
            _uiState.update { it.copy(isBusy = true) }
            try {
                when (usbSerial.ensureConnected()) {
                    is FcUsbSerialManager.ConnectOutcome.Connected -> {
                        val fc = usbSerial.queryFcStatus(_uiState.value.fcCurrent)
                        if (fc != null) {
                            _uiState.update { it.copy(fcCurrent = fc) }
                            recomputeFusedPrescription(resetOptionalSelection = false)
                            _snackbarEvents.tryEmit(
                                UiText.Resource(
                                    R.string.msg_fc_synced,
                                    listOf(
                                        fc.craftName,
                                        fc.activePidProfile + 1,
                                        FormatUtils.formatBytes(fc.flashUsedBytes)
                                    )
                                )
                            )
                        } else {
                            _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_usb_disconnected_error))
                        }
                    }
                    FcUsbSerialManager.ConnectOutcome.PermissionDenied -> {
                        _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_usb_permission_denied))
                    }
                    else -> {
                        _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_no_fc_detected))
                    }
                }
            } finally {
                _uiState.update { it.copy(isBusy = false) }
            }
        }
    }

    fun onReadFcUsbClicked() {
        if (_uiState.value.isBusy) return
        viewModelScope.launch {
            _uiState.update {
                it.copy(
                    isBusy = true,
                    transferProgress = TransferProgressState(isFromUsb = true)
                )
            }
            try {
                when (usbSerial.ensureConnected()) {
                    FcUsbSerialManager.ConnectOutcome.NoDeviceFound -> {
                        _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_no_fc_detected))
                        return@launch
                    }
                    FcUsbSerialManager.ConnectOutcome.PermissionDenied -> {
                        _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_usb_permission_denied))
                        return@launch
                    }
                    is FcUsbSerialManager.ConnectOutcome.OpenError -> {
                        _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_no_fc_detected))
                        return@launch
                    }
                    is FcUsbSerialManager.ConnectOutcome.Connected -> Unit
                }

                val summary = usbSerial.backupAndAnalyzeBlackbox(
                    analyzerHandle = analyzerHandle,
                    storageRepo = storageRepo,
                    baseFc = _uiState.value.fcCurrent,
                    onProgress = { cur, total, kbps, proto, frames ->
                        _uiState.update { state ->
                            state.copy(
                                transferProgress = TransferProgressState(
                                    isFromUsb = true,
                                    protocolLabel = proto,
                                    currentBytes = cur,
                                    totalBytes = total,
                                    speedKbps = kbps,
                                    validFramesSoFar = frames
                                )
                            )
                        }
                    }
                )

                refreshSavedBackups()

                if (summary == null) {
                    _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_usb_disconnected_error))
                    return@launch
                }

                // Immediately run AeroScope V2 deep evaluation on the downloaded BBL file!
                var aeroReport: AeroScopeEvaluation? = null
                if (summary.savedInternalFile != null && summary.savedInternalFile.exists()) {
                    _uiState.update {
                        it.copy(
                            transferProgress = TransferProgressState(
                                isFromUsb = false,
                                protocolLabel = summary.savedFileName
                            )
                        )
                    }
                    aeroReport = runAeroScopeOnFile(
                        bblFile = summary.savedInternalFile,
                        displayName = summary.savedFileName,
                        requestedLogIndex = 0
                    )
                }

                _uiState.update { state ->
                    state.copy(
                        fcCurrent = summary.updatedFc,
                        analysis = summary.analysis,
                        aeroScopeReport = aeroReport,
                        reportTab = ReportTab.SUMMARY,
                        activeSourceLabel = summary.savedFileName.ifEmpty { summary.updatedFc.craftName },
                        eraseDialog = EraseDialogState(
                            fromHome = false,
                            savedFileName = summary.savedFileName,
                            lastDownloadSpeedKbps = summary.speedKbps,
                            autoOpenReportOnDismiss = aeroReport != null
                        )
                    )
                }
                recomputeFusedPrescription(resetOptionalSelection = true)

                if (summary.analysis.validFrameCount == 0 && aeroReport == null) {
                    _snackbarEvents.tryEmit(
                        UiText.Resource(
                            R.string.msg_bbl_read_zero_frames,
                            listOf(FormatUtils.formatBytes(summary.bytesDownloaded))
                        )
                    )
                }
            } finally {
                _uiState.update {
                    it.copy(
                        isBusy = false,
                        transferProgress = null
                    )
                }
            }
        }
    }

    // =========================================================================
    // Load .BBL (History Picker + SAF System Document Picker)
    // =========================================================================

    fun onOpenBblPicker() {
        refreshSavedBackups()
        _uiState.update { it.copy(showBblPicker = true) }
    }

    fun onDismissBblPicker() {
        _uiState.update { it.copy(showBblPicker = false) }
    }

    fun onSelectSavedBackup(entry: SavedBblEntry) {
        if (_uiState.value.isBusy) return
        _uiState.update { it.copy(showBblPicker = false) }
        viewModelScope.launch {
            parseAndEvaluateLocalFile(
                sourceFile = entry.internalFile,
                displayName = entry.fileName
            )
        }
    }

    fun onSelectExternalUri(uri: Uri) {
        if (_uiState.value.isBusy) return
        _uiState.update { it.copy(showBblPicker = false) }
        viewModelScope.launch {
            val opened = withContext(Dispatchers.IO) { storageRepo.openUriInputStream(uri) }
            if (opened == null) {
                _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_bbl_load_failed))
                return@launch
            }
            val (name, sizeAndStream) = opened
            val (size, rawStream) = sizeAndStream
            parseExternalStreamToCacheAndEvaluate(
                displayName = name,
                totalSize = size,
                rawInputStream = rawStream
            )
        }
    }

    private suspend fun parseAndEvaluateLocalFile(sourceFile: File, displayName: String) {
        val totalSize = sourceFile.length()
        _uiState.update {
            it.copy(
                isBusy = true,
                transferProgress = TransferProgressState(
                    isFromUsb = false,
                    protocolLabel = displayName,
                    totalBytes = totalSize
                )
            )
        }

        try {
            val streamResult = withContext(Dispatchers.IO) {
                feedStreamAnalyzerFromInput(
                    displayName = displayName,
                    totalSize = totalSize,
                    input = BufferedInputStream(FileInputStream(sourceFile), 65536),
                    mirrorToFile = null
                )
            }

            _uiState.update {
                it.copy(transferProgress = TransferProgressState(isFromUsb = false, protocolLabel = displayName))
            }

            val aeroReport = runAeroScopeOnFile(
                bblFile = sourceFile,
                displayName = displayName,
                requestedLogIndex = 0
            )

            if (_uiState.value.isUsbConnected) {
                val syncedFc = usbSerial.queryFcStatus(_uiState.value.fcCurrent)
                if (syncedFc != null) {
                    _uiState.update { it.copy(fcCurrent = syncedFc) }
                }
            }

            _uiState.update {
                it.copy(
                    analysis = streamResult,
                    aeroScopeReport = aeroReport,
                    reportTab = ReportTab.SUMMARY,
                    activeSourceLabel = displayName,
                    currentStep = if (aeroReport != null) WizardStep.STEP_1D_REPORT else WizardStep.STEP_1_METRICS
                )
            }
            recomputeFusedPrescription(resetOptionalSelection = true)

            if (aeroReport != null) {
                _snackbarEvents.tryEmit(
                    UiText.Resource(
                        R.string.msg_bbl_loaded_success,
                        listOf(displayName, aeroReport.healthScore, aeroReport.frameCount)
                    )
                )
            } else {
                _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_bbl_load_failed))
            }
        } catch (e: Exception) {
            logger.log("FILE_BBL", "Analyze exception ($displayName): ${e.message}")
            _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_bbl_load_failed))
        } finally {
            _uiState.update { it.copy(isBusy = false, transferProgress = null) }
        }
    }

    private suspend fun parseExternalStreamToCacheAndEvaluate(
        displayName: String,
        totalSize: Long,
        rawInputStream: InputStream
    ) {
        val tempFile = storageRepo.prepareExternalTempBblFile()
        _uiState.update {
            it.copy(
                isBusy = true,
                transferProgress = TransferProgressState(
                    isFromUsb = false,
                    protocolLabel = displayName,
                    totalBytes = totalSize
                )
            )
        }

        try {
            val streamResult = withContext(Dispatchers.IO) {
                feedStreamAnalyzerFromInput(
                    displayName = displayName,
                    totalSize = totalSize,
                    input = BufferedInputStream(rawInputStream, 65536),
                    mirrorToFile = tempFile
                )
            }

            _uiState.update {
                it.copy(transferProgress = TransferProgressState(isFromUsb = false, protocolLabel = displayName))
            }

            val aeroReport = runAeroScopeOnFile(
                bblFile = tempFile,
                displayName = displayName,
                requestedLogIndex = 0
            )

            if (_uiState.value.isUsbConnected) {
                val syncedFc = usbSerial.queryFcStatus(_uiState.value.fcCurrent)
                if (syncedFc != null) {
                    _uiState.update { it.copy(fcCurrent = syncedFc) }
                }
            }

            _uiState.update {
                it.copy(
                    analysis = streamResult,
                    aeroScopeReport = aeroReport,
                    reportTab = ReportTab.SUMMARY,
                    activeSourceLabel = displayName,
                    currentStep = if (aeroReport != null) WizardStep.STEP_1D_REPORT else WizardStep.STEP_1_METRICS
                )
            }
            recomputeFusedPrescription(resetOptionalSelection = true)

            if (aeroReport != null) {
                _snackbarEvents.tryEmit(
                    UiText.Resource(
                        R.string.msg_bbl_loaded_success,
                        listOf(displayName, aeroReport.healthScore, aeroReport.frameCount)
                    )
                )
            } else {
                _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_bbl_load_failed))
            }
        } catch (e: Exception) {
            logger.log("FILE_BBL", "External file load failed ($displayName): ${e.message}")
            _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_bbl_load_failed))
        } finally {
            _uiState.update { it.copy(isBusy = false, transferProgress = null) }
        }
    }

    private fun feedStreamAnalyzerFromInput(
        displayName: String,
        totalSize: Long,
        input: InputStream,
        mirrorToFile: File?
    ): BlackboxAnalysisResult {
        AeroTuneNative.nativeResetAnalyzer(analyzerHandle)
        val buf = ByteArray(16384)
        var done = 0L
        val t0 = SystemClock.elapsedRealtime()
        var lastProg = 0L

        val outMirror = mirrorToFile?.let { BufferedOutputStream(FileOutputStream(it), 65536) }
        try {
            input.use { ins ->
                while (true) {
                    val n = ins.read(buf)
                    if (n <= 0) break
                    outMirror?.write(buf, 0, n)
                    AeroTuneNative.nativeFeedChunk(analyzerHandle, buf, 0, n)
                    done += n.toLong()

                    val now = SystemClock.elapsedRealtime()
                    if (now - lastProg >= 160L || (totalSize > 0L && done >= totalSize)) {
                        lastProg = now
                        val dtSec = max(1L, now - t0) / 1000f
                        val kbps = (done / 1024f) / dtSec
                        val estTotal = if (totalSize > 0L) totalSize else done
                        val frames = AeroTuneNative.nativeGetValidFrameCount(analyzerHandle)
                        _uiState.update { state ->
                            state.copy(
                                transferProgress = TransferProgressState(
                                    isFromUsb = false,
                                    protocolLabel = displayName,
                                    currentBytes = done,
                                    totalBytes = estTotal,
                                    speedKbps = kbps,
                                    validFramesSoFar = frames
                                )
                            )
                        }
                    }
                }
            }
        } finally {
            try {
                outMirror?.flush()
                outMirror?.close()
            } catch (_: Exception) {
            }
        }
        return AeroTuneNative.finalizeToModel(analyzerHandle)
    }

    fun onDeleteSavedBackup(entry: SavedBblEntry) {
        viewModelScope.launch(Dispatchers.IO) {
            storageRepo.deleteBackup(entry)
            val updated = storageRepo.listSavedBackups()
            _uiState.update { it.copy(savedBackups = updated) }
            _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_file_deleted, listOf(entry.fileName)))
        }
    }

    fun getShareBackupUri(entry: SavedBblEntry): Uri {
        return storageRepo.getShareUri(entry)
    }

    // =========================================================================
    // Step 1B: Erase Blackbox Flash
    // =========================================================================

    fun onEraseFromHomeClicked() {
        if (_uiState.value.isBusy) return
        _uiState.update {
            it.copy(
                eraseDialog = EraseDialogState(fromHome = true)
            )
        }
    }

    fun onDismissEraseDialog() {
        val dlg = _uiState.value.eraseDialog ?: return
        if (dlg.isErasing) return
        val shouldOpenReport = dlg.autoOpenReportOnDismiss && _uiState.value.aeroScopeReport != null
        _uiState.update {
            it.copy(
                eraseDialog = null,
                currentStep = if (shouldOpenReport) WizardStep.STEP_1D_REPORT else it.currentStep
            )
        }
    }

    fun onConfirmEraseFlash() {
        val dlg = _uiState.value.eraseDialog ?: return
        if (dlg.isErasing || _uiState.value.isBusy) return

        viewModelScope.launch {
            _uiState.update { state ->
                state.copy(
                    isBusy = true,
                    eraseDialog = dlg.copy(isErasing = true, elapsedSec = 0, flashReadyObserved = false)
                )
            }

            try {
                when (usbSerial.ensureConnected()) {
                    FcUsbSerialManager.ConnectOutcome.NoDeviceFound -> {
                        _uiState.update { it.copy(eraseDialog = null) }
                        _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_no_fc_detected))
                        return@launch
                    }
                    FcUsbSerialManager.ConnectOutcome.PermissionDenied -> {
                        _uiState.update { it.copy(eraseDialog = null) }
                        _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_usb_permission_denied))
                        return@launch
                    }
                    is FcUsbSerialManager.ConnectOutcome.OpenError -> {
                        _uiState.update { it.copy(eraseDialog = null) }
                        _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_no_fc_detected))
                        return@launch
                    }
                    is FcUsbSerialManager.ConnectOutcome.Connected -> Unit
                }

                val preUsed = _uiState.value.fcCurrent.flashUsedBytes
                val (ok, updatedFc) = usbSerial.eraseBlackboxFlashWithWait(
                    baseFc = _uiState.value.fcCurrent,
                    maxWaitMs = 60_000L,
                    onProgress = { sec, ready ->
                        _uiState.update { state ->
                            val curDlg = state.eraseDialog ?: return@update state
                            state.copy(
                                eraseDialog = curDlg.copy(
                                    isErasing = true,
                                    elapsedSec = sec,
                                    flashReadyObserved = ready
                                )
                            )
                        }
                    }
                )

                if (updatedFc != null) {
                    _uiState.update { it.copy(fcCurrent = updatedFc) }
                }

                if (ok) {
                    if (preUsed == 0L && (_uiState.value.eraseDialog?.elapsedSec ?: 0) == 0) {
                        _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_erase_already_empty))
                    }
                    _uiState.update { state ->
                        val curDlg = state.eraseDialog
                        state.copy(
                            eraseDialog = curDlg?.copy(
                                isErasing = false,
                                isEraseCompleted = true
                            )
                        )
                    }
                } else {
                    val openReport = dlg.autoOpenReportOnDismiss && _uiState.value.aeroScopeReport != null
                    _uiState.update {
                        it.copy(
                            eraseDialog = null,
                            currentStep = if (openReport) WizardStep.STEP_1D_REPORT else it.currentStep
                        )
                    }
                    _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_erase_timeout))
                }
            } finally {
                _uiState.update { it.copy(isBusy = false) }
            }
        }
    }

    // =========================================================================
    // Guided Wizard Step 1 -> Report -> Step 2 ~ Step 5 & Unified Write
    // =========================================================================

    fun onHomeNextClicked() {
        val hasReport = _uiState.value.aeroScopeReport != null
        _uiState.update {
            it.copy(
                currentStep = if (hasReport) WizardStep.STEP_1D_REPORT else WizardStep.STEP_2_FLIGHT_STYLE
            )
        }
    }

    fun onProceedFromReportToWizard() {
        _uiState.update { it.copy(currentStep = WizardStep.STEP_2_FLIGHT_STYLE) }
    }

    fun onSelectFlightStyle(style: FlightStyle) {
        _uiState.update {
            it.copy(
                selectedStyle = style,
                currentStep = WizardStep.STEP_3_PILOT_FEEL
            )
        }
        recomputeFusedPrescription(resetOptionalSelection = false)
    }

    fun onSelectPilotFeel(feel: PilotFeel) {
        _uiState.update {
            it.copy(
                selectedFeel = feel,
                currentStep = WizardStep.STEP_4_MOTOR_TEMP
            )
        }
        recomputeFusedPrescription(resetOptionalSelection = false)
    }

    fun onSelectMotorTemp(temp: MotorTempState) {
        _uiState.update {
            it.copy(
                selectedTemp = temp,
                currentStep = WizardStep.STEP_5_PRESCRIPTION
            )
        }
        recomputeFusedPrescription(resetOptionalSelection = true)
    }

    fun onNavigateBack(): Boolean {
        val state = _uiState.value
        val prev = when (state.currentStep) {
            WizardStep.STEP_1_METRICS -> return false
            WizardStep.STEP_1D_REPORT -> WizardStep.STEP_1_METRICS
            WizardStep.STEP_2_FLIGHT_STYLE -> {
                if (state.aeroScopeReport != null) WizardStep.STEP_1D_REPORT else WizardStep.STEP_1_METRICS
            }
            WizardStep.STEP_3_PILOT_FEEL -> WizardStep.STEP_2_FLIGHT_STYLE
            WizardStep.STEP_4_MOTOR_TEMP -> WizardStep.STEP_3_PILOT_FEEL
            WizardStep.STEP_5_PRESCRIPTION -> WizardStep.STEP_4_MOTOR_TEMP
        }
        _uiState.update { it.copy(currentStep = prev) }
        return true
    }

    fun onRestartWizard() {
        _uiState.update { it.copy(currentStep = WizardStep.STEP_1_METRICS) }
    }

    fun onStep5PrimaryAction() {
        if (_uiState.value.isBusy) return
        viewModelScope.launch {
            _uiState.update { it.copy(isBusy = true) }
            try {
                // If FC is not yet connected, connect & sync live status first so pilot confirms real Cur -> New
                if (!_uiState.value.isUsbConnected) {
                    when (usbSerial.ensureConnected()) {
                        is FcUsbSerialManager.ConnectOutcome.Connected -> {
                            val synced = usbSerial.queryFcStatus(_uiState.value.fcCurrent)
                            if (synced != null) {
                                _uiState.update { it.copy(fcCurrent = synced) }
                                recomputeFusedPrescription(resetOptionalSelection = false)
                                _snackbarEvents.tryEmit(
                                    UiText.Resource(
                                        R.string.msg_fc_synced,
                                        listOf(
                                            synced.craftName,
                                            synced.activePidProfile + 1,
                                            FormatUtils.formatBytes(synced.flashUsedBytes)
                                        )
                                    )
                                )
                            } else {
                                _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_usb_disconnected_error))
                            }
                        }
                        FcUsbSerialManager.ConnectOutcome.PermissionDenied -> {
                            _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_usb_permission_denied))
                        }
                        else -> {
                            _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_no_fc_detected))
                        }
                    }
                    return@launch
                }

                val state = _uiState.value
                val fused = state.fusedPrescription
                val checked = state.checkedOptionalParams
                val activeItems = fused.activeMergedItems(checked)

                if (activeItems.isEmpty()) {
                    _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_no_changes_to_write))
                    return@launch
                }

                // Route A: Pure raw MSP PID write (fast, no reboot, only when Sliders OFF & no Filter/FF/TPA/d_min items)
                if (fused.canExecuteViaPureMsp(checked)) {
                    val targetFc = state.fcCurrent.copy(
                        roll = fused.newRoll,
                        pitch = fused.newPitch,
                        yaw = fused.newYaw
                    )
                    val writtenFc = usbSerial.writePidOnly(targetFc)
                    if (writtenFc != null) {
                        _uiState.update {
                            it.copy(
                                fcCurrent = writtenFc,
                                currentStep = WizardStep.STEP_1_METRICS
                            )
                        }
                        recomputeFusedPrescription(resetOptionalSelection = false)
                        _snackbarEvents.tryEmit(
                            UiText.Resource(
                                R.string.msg_pid_written_success,
                                listOf(writtenFc.activePidProfile + 1)
                            )
                        )
                    } else {
                        _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_pid_write_failed))
                    }
                    return@launch
                }

                // Route B: Atomic Betaflight USB CLI Transaction (# -> profile N -> set ... -> simplified_tuning apply -> save)
                val outcome = usbSerial.applyCliPrescriptionAtomically(
                    baseFc = state.fcCurrent,
                    items = activeItems,
                    needsSliderApply = fused.requiresSliderApply(checked)
                )

                when (outcome) {
                    is FcUsbSerialManager.CliApplyOutcome.Success -> {
                        _uiState.update {
                            it.copy(
                                fcCurrent = it.fcCurrent.copy(
                                    roll = fused.newRoll,
                                    pitch = fused.newPitch
                                ),
                                currentStep = WizardStep.STEP_1_METRICS
                            )
                        }
                        _snackbarEvents.tryEmit(
                            UiText.Resource(
                                R.string.msg_cli_written_success,
                                listOf(outcome.appliedCount, outcome.profileNumber)
                            )
                        )
                    }
                    is FcUsbSerialManager.CliApplyOutcome.AbortedRollback -> {
                        val ctx = getApplication<Application>()
                        val detail = when (val r = outcome.reason) {
                            FcUsbSerialManager.CliAbortReason.EnterCliFailed ->
                                ctx.getString(R.string.cli_err_enter_mode)
                            is FcUsbSerialManager.CliAbortReason.ProfileSwitchFailed ->
                                ctx.getString(R.string.cli_err_profile_switch, r.profileIndex)
                            is FcUsbSerialManager.CliAbortReason.ParameterRejected ->
                                ctx.getString(R.string.cli_err_param_rejected, r.parameter, r.value)
                            FcUsbSerialManager.CliAbortReason.SliderApplyFailed ->
                                ctx.getString(R.string.cli_err_slider_apply)
                        }
                        _snackbarEvents.tryEmit(
                            UiText.Resource(
                                R.string.msg_cli_write_failed,
                                listOf(detail)
                            )
                        )
                    }
                    FcUsbSerialManager.CliApplyOutcome.ConnectionFailed -> {
                        _snackbarEvents.tryEmit(UiText.Resource(R.string.msg_pid_write_failed))
                    }
                }
            } finally {
                _uiState.update { it.copy(isBusy = false) }
            }
        }
    }

    // =========================================================================
    // Diagnostics Log Dialog
    // =========================================================================

    fun onOpenLogsDialog() {
        _uiState.update { it.copy(showLogsDialog = true) }
    }

    fun onDismissLogsDialog() {
        _uiState.update { it.copy(showLogsDialog = false) }
    }

    fun onClearLogs() {
        logger.clear()
    }

    fun exportLogsUri(context: Context): Uri {
        return logger.exportToShareUri(context)
    }

    fun onOpenAboutDialog() {
        _uiState.update { it.copy(showAboutDialog = true) }
    }

    fun onDismissAboutDialog() {
        _uiState.update { it.copy(showAboutDialog = false) }
    }
}
