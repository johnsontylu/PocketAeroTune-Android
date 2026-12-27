package com.aerotune.pocket

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.view.WindowManager
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.material3.SnackbarHostState
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.aerotune.pocket.ui.AeroTuneViewModel
import com.aerotune.pocket.ui.screens.PocketAeroTuneScreen
import com.aerotune.pocket.ui.theme.PocketAeroTuneTheme

class MainActivity : ComponentActivity() {

    private val viewModel: AeroTuneViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge(
            statusBarStyle = SystemBarStyle.dark(android.graphics.Color.TRANSPARENT),
            navigationBarStyle = SystemBarStyle.dark(android.graphics.Color.TRANSPARENT)
        )
        super.onCreate(savedInstanceState)

        // Keep screen awake during field operations so USB BBL transfers and SPI Flash erase never sleep
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)

        setContent {
            PocketAeroTuneTheme {
                val uiState by viewModel.uiState.collectAsStateWithLifecycle()
                val logs by viewModel.diagnosticLogs.collectAsStateWithLifecycle()
                val snackbarHostState = remember { SnackbarHostState() }

                val openDocumentLauncher = rememberLauncherForActivityResult(
                    contract = ActivityResultContracts.OpenDocument()
                ) { uri: Uri? ->
                    if (uri != null) {
                        viewModel.onSelectExternalUri(uri)
                    }
                }

                LaunchedEffect(Unit) {
                    viewModel.snackbarEvents.collect { uiText ->
                        snackbarHostState.showSnackbar(uiText.asString(this@MainActivity))
                    }
                }

                PocketAeroTuneScreen(
                    state = uiState,
                    logs = logs,
                    snackbarHostState = snackbarHostState,
                    onQuickSyncFc = { viewModel.onQuickSyncFcClicked() },
                    onReadFcUsb = { viewModel.onReadFcUsbClicked() },
                    onOpenBblPicker = { viewModel.onOpenBblPicker() },
                    onDismissBblPicker = { viewModel.onDismissBblPicker() },
                    onBrowseDeviceBbl = {
                        openDocumentLauncher.launch(arrayOf("*/*"))
                    },
                    onSelectSavedBackup = { entry -> viewModel.onSelectSavedBackup(entry) },
                    onShareSavedBackup = { entry ->
                        shareUri(
                            uri = viewModel.getShareBackupUri(entry),
                            mimeType = "application/octet-stream",
                            subject = entry.fileName
                        )
                    },
                    onDeleteSavedBackup = { entry -> viewModel.onDeleteSavedBackup(entry) },
                    onEraseFromHome = { viewModel.onEraseFromHomeClicked() },
                    onConfirmEraseFlash = { viewModel.onConfirmEraseFlash() },
                    onDismissEraseDialog = { viewModel.onDismissEraseDialog() },
                    onHomeNextClicked = { viewModel.onHomeNextClicked() },
                    onOpenReportScreen = { viewModel.onOpenReportScreen() },
                    onSelectReportTab = { tab -> viewModel.onSelectReportTab(tab) },
                    onSwitchLogIndex = { logIdx -> viewModel.onSwitchAeroScopeLogIndex(logIdx) },
                    onCopyText = { text -> copyPlainText(text) },
                    onShareHtmlReport = {
                        val uri = viewModel.getReportHtmlShareUri()
                        if (uri != null) {
                            shareUri(
                                uri = uri,
                                mimeType = "text/html",
                                subject = getString(R.string.step_report_title)
                            )
                        }
                    },
                    onProceedFromReportToWizard = { viewModel.onProceedFromReportToWizard() },
                    onSelectFlightStyle = { style -> viewModel.onSelectFlightStyle(style) },
                    onSelectPilotFeel = { feel -> viewModel.onSelectPilotFeel(feel) },
                    onSelectMotorTemp = { temp -> viewModel.onSelectMotorTemp(temp) },
                    onToggleOptionalParam = { param -> viewModel.onToggleOptionalParam(param) },
                    onStep5PrimaryAction = { viewModel.onStep5PrimaryAction() },
                    onNavigateBack = { viewModel.onNavigateBack() },
                    onRestartWizard = { viewModel.onRestartWizard() },
                    onOpenLogs = { viewModel.onOpenLogsDialog() },
                    onDismissLogs = { viewModel.onDismissLogsDialog() },
                    onCopyLogs = { copyPlainText(viewModel.logger.dumpText()) },
                    onExportLogs = {
                        val uri = viewModel.exportLogsUri(this@MainActivity)
                        shareUri(
                            uri = uri,
                            mimeType = "text/plain",
                            subject = getString(R.string.logs_sheet_title)
                        )
                    },
                    onClearLogs = { viewModel.onClearLogs() },
                    onOpenAbout = { viewModel.onOpenAboutDialog() },
                    onDismissAbout = { viewModel.onDismissAboutDialog() }
                )
            }
        }
    }

    override fun onResume() {
        super.onResume()
        viewModel.refreshUsbPresence()
    }

    private fun copyPlainText(text: String) {
        val clipboard = getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
        val clip = ClipData.newPlainText(getString(R.string.app_name), text)
        clipboard.setPrimaryClip(clip)
        Toast.makeText(this, getString(R.string.logs_copied_toast), Toast.LENGTH_SHORT).show()
    }

    private fun shareUri(uri: Uri, mimeType: String, subject: String) {
        val sendIntent = Intent(Intent.ACTION_SEND).apply {
            type = mimeType
            putExtra(Intent.EXTRA_STREAM, uri)
            putExtra(Intent.EXTRA_SUBJECT, subject)
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
        startActivity(Intent.createChooser(sendIntent, subject))
    }
}
