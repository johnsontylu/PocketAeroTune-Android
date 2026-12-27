package com.aerotune.pocket.ui.screens

import android.annotation.SuppressLint
import android.webkit.WebSettings
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.systemBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowForward
import androidx.compose.material.icons.automirrored.filled.Article
import androidx.compose.material.icons.filled.Analytics
import androidx.compose.material.icons.filled.CheckCircle
import androidx.compose.material.icons.filled.ContentCopy
import androidx.compose.material.icons.filled.Delete
import androidx.compose.material.icons.filled.DeleteForever
import androidx.compose.material.icons.filled.FolderOpen
import androidx.compose.material.icons.filled.Info
import androidx.compose.material.icons.filled.Lock
import androidx.compose.material.icons.filled.Share
import androidx.compose.material.icons.filled.Sync
import androidx.compose.material.icons.filled.Usb
import androidx.compose.material.icons.filled.Warning
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.Checkbox
import androidx.compose.material3.CheckboxDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Surface
import androidx.compose.material3.Tab
import androidx.compose.material3.TabRow
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import com.aerotune.pocket.BuildConfig
import com.aerotune.pocket.R
import com.aerotune.pocket.model.AeroScopeEvaluation
import com.aerotune.pocket.model.AeroScopeFinding
import com.aerotune.pocket.model.EraseDialogState
import com.aerotune.pocket.model.FlightStyle
import com.aerotune.pocket.model.MotorTempState
import com.aerotune.pocket.model.PilotFeel
import com.aerotune.pocket.model.PrescriptionChangeItem
import com.aerotune.pocket.model.ReportTab
import com.aerotune.pocket.model.SavedBblEntry
import com.aerotune.pocket.model.TransferProgressState
import com.aerotune.pocket.model.WizardStep
import com.aerotune.pocket.ui.AeroTuneUiState
import com.aerotune.pocket.ui.components.FormatUtils
import com.aerotune.pocket.ui.theme.AeroAmber
import com.aerotune.pocket.ui.theme.AeroBgDeep
import com.aerotune.pocket.ui.theme.AeroBorderSubtle
import com.aerotune.pocket.ui.theme.AeroCyan
import com.aerotune.pocket.ui.theme.AeroEmerald
import com.aerotune.pocket.ui.theme.AeroRed
import com.aerotune.pocket.ui.theme.AeroSurfaceCard
import com.aerotune.pocket.ui.theme.AeroSurfaceElevated
import com.aerotune.pocket.ui.theme.AeroTextPrimary
import com.aerotune.pocket.ui.theme.AeroTextSecondary

@Composable
fun PocketAeroTuneScreen(
    state: AeroTuneUiState,
    logs: List<String>,
    snackbarHostState: SnackbarHostState,
    onQuickSyncFc: () -> Unit,
    onReadFcUsb: () -> Unit,
    onOpenBblPicker: () -> Unit,
    onDismissBblPicker: () -> Unit,
    onBrowseDeviceBbl: () -> Unit,
    onSelectSavedBackup: (SavedBblEntry) -> Unit,
    onShareSavedBackup: (SavedBblEntry) -> Unit,
    onDeleteSavedBackup: (SavedBblEntry) -> Unit,
    onEraseFromHome: () -> Unit,
    onConfirmEraseFlash: () -> Unit,
    onDismissEraseDialog: () -> Unit,
    onHomeNextClicked: () -> Unit,
    onOpenReportScreen: () -> Unit,
    onSelectReportTab: (ReportTab) -> Unit,
    onSwitchLogIndex: (Int) -> Unit,
    onCopyText: (String) -> Unit,
    onShareHtmlReport: () -> Unit,
    onProceedFromReportToWizard: () -> Unit,
    onSelectFlightStyle: (FlightStyle) -> Unit,
    onSelectPilotFeel: (PilotFeel) -> Unit,
    onSelectMotorTemp: (MotorTempState) -> Unit,
    onToggleOptionalParam: (String) -> Unit,
    onStep5PrimaryAction: () -> Unit,
    onNavigateBack: () -> Boolean,
    onRestartWizard: () -> Unit,
    onOpenLogs: () -> Unit,
    onDismissLogs: () -> Unit,
    onCopyLogs: () -> Unit,
    onExportLogs: () -> Unit,
    onClearLogs: () -> Unit,
    onOpenAbout: () -> Unit,
    onDismissAbout: () -> Unit
) {
    BackHandler(enabled = state.currentStep != WizardStep.STEP_1_METRICS) {
        onNavigateBack()
    }

    Scaffold(
        modifier = Modifier
            .fillMaxSize()
            .background(AeroBgDeep)
            .systemBarsPadding(),
        containerColor = AeroBgDeep,
        snackbarHost = { SnackbarHost(hostState = snackbarHostState) },
        topBar = {
            AeroTopStatusBar(
                state = state,
                onQuickSyncFc = onQuickSyncFc,
                onOpenLogs = onOpenLogs,
                onOpenAbout = onOpenAbout
            )
        }
    ) { innerPadding ->
        BoxWithConstraints(
            modifier = Modifier
                .fillMaxSize()
                .padding(innerPadding)
        ) {
            val isWideScreen = maxWidth >= 640.dp

            when (state.currentStep) {
                WizardStep.STEP_1_METRICS -> Step1MetricsContent(
                    state = state,
                    isWideScreen = isWideScreen,
                    onReadFcUsb = onReadFcUsb,
                    onOpenBblPicker = onOpenBblPicker,
                    onEraseFromHome = onEraseFromHome,
                    onOpenReportScreen = onOpenReportScreen,
                    onHomeNextClicked = onHomeNextClicked,
                    onOpenAbout = onOpenAbout
                )
                WizardStep.STEP_1D_REPORT -> AeroScopeReportScreen(
                    state = state,
                    onSelectTab = onSelectReportTab,
                    onSwitchLogIndex = onSwitchLogIndex,
                    onCopyText = onCopyText,
                    onShareHtmlReport = onShareHtmlReport,
                    onBackHome = onRestartWizard,
                    onProceedWizard = onProceedFromReportToWizard
                )
                WizardStep.STEP_2_FLIGHT_STYLE -> Step2FlightStyleContent(
                    state = state,
                    isWideScreen = isWideScreen,
                    onSelectStyle = onSelectFlightStyle,
                    onBack = { onNavigateBack() }
                )
                WizardStep.STEP_3_PILOT_FEEL -> Step3PilotFeelContent(
                    state = state,
                    isWideScreen = isWideScreen,
                    onSelectFeel = onSelectPilotFeel,
                    onBack = { onNavigateBack() }
                )
                WizardStep.STEP_4_MOTOR_TEMP -> Step4MotorTempContent(
                    state = state,
                    isWideScreen = isWideScreen,
                    onSelectTemp = onSelectMotorTemp,
                    onBack = { onNavigateBack() }
                )
                WizardStep.STEP_5_PRESCRIPTION -> Step5PrescriptionContent(
                    state = state,
                    isWideScreen = isWideScreen,
                    onToggleOptionalParam = onToggleOptionalParam,
                    onCopyCli = onCopyText,
                    onPrimaryAction = onStep5PrimaryAction,
                    onBack = { onNavigateBack() },
                    onRestart = onRestartWizard
                )
            }
        }
    }

    state.transferProgress?.let { progress ->
        TransferProgressDialog(progress = progress)
    }

    state.eraseDialog?.let { eraseState ->
        Step1BEraseDialog(
            state = state,
            eraseState = eraseState,
            onConfirmErase = onConfirmEraseFlash,
            onDismiss = onDismissEraseDialog
        )
    }

    if (state.showBblPicker) {
        LoadBblPickerDialog(
            backups = state.savedBackups,
            onBrowseDevice = onBrowseDeviceBbl,
            onSelectBackup = onSelectSavedBackup,
            onShareBackup = onShareSavedBackup,
            onDeleteBackup = onDeleteSavedBackup,
            onDismiss = onDismissBblPicker
        )
    }

    if (state.showLogsDialog) {
        DiagnosticLogsDialog(
            logs = logs,
            onCopy = onCopyLogs,
            onExport = onExportLogs,
            onClear = onClearLogs,
            onDismiss = onDismissLogs
        )
    }

    if (state.showAboutDialog) {
        AboutAppDialog(
            onCopyRepoUrl = onCopyText,
            onDismiss = onDismissAbout
        )
    }
}

@Composable
private fun AeroTopStatusBar(
    state: AeroTuneUiState,
    onQuickSyncFc: () -> Unit,
    onOpenLogs: () -> Unit,
    onOpenAbout: () -> Unit
) {
    val stepBadgeNum = when (state.currentStep) {
        WizardStep.STEP_1_METRICS -> stringResource(R.string.step_num_1)
        WizardStep.STEP_1D_REPORT -> stringResource(R.string.step_num_report)
        WizardStep.STEP_2_FLIGHT_STYLE -> stringResource(R.string.step_num_2)
        WizardStep.STEP_3_PILOT_FEEL -> stringResource(R.string.step_num_3)
        WizardStep.STEP_4_MOTOR_TEMP -> stringResource(R.string.step_num_4)
        WizardStep.STEP_5_PRESCRIPTION -> stringResource(R.string.step_num_5)
    }
    val stepTitle = when (state.currentStep) {
        WizardStep.STEP_1_METRICS -> stringResource(R.string.step1_title)
        WizardStep.STEP_1D_REPORT -> stringResource(R.string.step_report_title)
        WizardStep.STEP_2_FLIGHT_STYLE -> stringResource(R.string.step2_title)
        WizardStep.STEP_3_PILOT_FEEL -> stringResource(R.string.step3_title)
        WizardStep.STEP_4_MOTOR_TEMP -> stringResource(R.string.step4_title)
        WizardStep.STEP_5_PRESCRIPTION -> stringResource(R.string.step5_title)
    }

    Surface(
        color = AeroSurfaceCard,
        border = BorderStroke(1.dp, AeroBorderSubtle),
        modifier = Modifier.fillMaxWidth()
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 14.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Column(
                modifier = Modifier
                    .weight(1f)
                    .clip(RoundedCornerShape(8.dp))
                    .clickable(onClickLabel = stringResource(R.string.action_about_app)) { onOpenAbout() }
                    .padding(vertical = 2.dp, horizontal = 2.dp)
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Surface(
                        color = AeroCyan.copy(alpha = 0.16f),
                        shape = RoundedCornerShape(6.dp),
                        border = BorderStroke(1.dp, AeroCyan.copy(alpha = 0.5f))
                    ) {
                        Text(
                            text = stringResource(R.string.step_badge_format, stepBadgeNum),
                            style = MaterialTheme.typography.labelSmall,
                            fontWeight = FontWeight.Bold,
                            color = AeroCyan,
                            modifier = Modifier.padding(horizontal = 7.dp, vertical = 3.dp)
                        )
                    }
                    Spacer(modifier = Modifier.width(8.dp))
                    Text(
                        text = stringResource(R.string.app_name),
                        style = MaterialTheme.typography.titleMedium,
                        fontWeight = FontWeight.ExtraBold,
                        color = AeroTextPrimary,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.weight(1f, fill = false)
                    )
                    Spacer(modifier = Modifier.width(5.dp))
                    Icon(
                        imageVector = Icons.Default.Info,
                        contentDescription = stringResource(R.string.action_about_app),
                        tint = AeroTextSecondary.copy(alpha = 0.78f),
                        modifier = Modifier.size(15.dp)
                    )
                }
                Spacer(modifier = Modifier.height(2.dp))
                Text(
                    text = stepTitle,
                    style = MaterialTheme.typography.bodySmall,
                    color = AeroTextSecondary,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }

            Row(verticalAlignment = Alignment.CenterVertically) {
                val fcChipColor = when {
                    state.isUsbConnected -> AeroEmerald
                    state.isUsbCandidatePresent -> AeroAmber
                    else -> AeroTextSecondary
                }
                val fcChipText = when {
                    state.isUsbConnected -> stringResource(
                        R.string.status_fc_connected,
                        state.fcCurrent.craftName,
                        state.fcCurrent.activePidProfile + 1
                    )
                    state.isUsbCandidatePresent -> stringResource(R.string.status_fc_usb_ready)
                    else -> stringResource(R.string.status_fc_disconnected)
                }

                Surface(
                    color = fcChipColor.copy(alpha = 0.14f),
                    shape = RoundedCornerShape(8.dp),
                    border = BorderStroke(1.dp, fcChipColor.copy(alpha = 0.55f)),
                    modifier = Modifier
                        .clip(RoundedCornerShape(8.dp))
                        .clickable(enabled = !state.isBusy) { onQuickSyncFc() }
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 9.dp, vertical = 6.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Icon(
                            imageVector = if (state.isUsbConnected) Icons.Default.Usb else Icons.Default.Sync,
                            contentDescription = stringResource(R.string.action_refresh_fc),
                            tint = fcChipColor,
                            modifier = Modifier.size(15.dp)
                        )
                        Spacer(modifier = Modifier.width(5.dp))
                        Text(
                            text = fcChipText,
                            style = MaterialTheme.typography.labelMedium,
                            fontWeight = FontWeight.Bold,
                            color = fcChipColor,
                            maxLines = 1
                        )
                    }
                }

                IconButton(onClick = onOpenLogs) {
                    Icon(
                        imageVector = Icons.AutoMirrored.Filled.Article,
                        contentDescription = stringResource(R.string.action_view_logs),
                        tint = AeroCyan
                    )
                }
            }
        }
    }
}

// =============================================================================
// STEP 1: Home / 5 Objective Metrics & AeroScope Quick Entry Card
// =============================================================================

@Composable
private fun Step1MetricsContent(
    state: AeroTuneUiState,
    isWideScreen: Boolean,
    onReadFcUsb: () -> Unit,
    onOpenBblPicker: () -> Unit,
    onEraseFromHome: () -> Unit,
    onOpenReportScreen: () -> Unit,
    onHomeNextClicked: () -> Unit,
    onOpenAbout: () -> Unit
) {
    if (isWideScreen) {
        Row(
            modifier = Modifier
                .fillMaxSize()
                .padding(14.dp),
            horizontalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            Column(
                modifier = Modifier
                    .weight(1.15f)
                    .fillMaxHeight()
                    .verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                state.aeroScopeReport?.let { rep ->
                    HomeAeroScopeBannerCard(report = rep, onOpenReport = onOpenReportScreen)
                }
                FiveMetricsColumn(state = state)
            }
            Column(
                modifier = Modifier
                    .weight(0.85f)
                    .fillMaxHeight()
                    .verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                FcAndSourceSummaryCard(state = state)
                PrimaryActionsGrid(
                    isBusy = state.isBusy,
                    hasReport = state.aeroScopeReport != null,
                    onReadFcUsb = onReadFcUsb,
                    onOpenBblPicker = onOpenBblPicker,
                    onEraseFromHome = onEraseFromHome,
                    onNextClicked = onHomeNextClicked
                )
                HomeVersionFooter(onOpenAbout = onOpenAbout)
            }
        }
    } else {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .verticalScroll(rememberScrollState())
                .padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            FcAndSourceSummaryCard(state = state)
            state.aeroScopeReport?.let { rep ->
                HomeAeroScopeBannerCard(report = rep, onOpenReport = onOpenReportScreen)
            }
            FiveMetricsColumn(state = state)
            Spacer(modifier = Modifier.height(2.dp))
            PrimaryActionsGrid(
                isBusy = state.isBusy,
                hasReport = state.aeroScopeReport != null,
                onReadFcUsb = onReadFcUsb,
                onOpenBblPicker = onOpenBblPicker,
                onEraseFromHome = onEraseFromHome,
                onNextClicked = onHomeNextClicked
            )
            HomeVersionFooter(onOpenAbout = onOpenAbout)
        }
    }
}

@Composable
private fun HomeVersionFooter(onOpenAbout: () -> Unit) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(8.dp))
            .clickable(onClickLabel = stringResource(R.string.action_about_app)) { onOpenAbout() }
            .padding(vertical = 8.dp, horizontal = 8.dp),
        horizontalArrangement = Arrangement.Center,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Icon(
            imageVector = Icons.Default.Info,
            contentDescription = null,
            tint = AeroTextSecondary.copy(alpha = 0.72f),
            modifier = Modifier.size(14.dp)
        )
        Spacer(modifier = Modifier.width(6.dp))
        Text(
            text = stringResource(
                R.string.home_version_footer,
                BuildConfig.VERSION_NAME,
                BuildConfig.VERSION_CODE
            ),
            style = MaterialTheme.typography.labelSmall,
            fontFamily = FontFamily.Monospace,
            color = AeroTextSecondary.copy(alpha = 0.8f),
            maxLines = 1,
            overflow = TextOverflow.Ellipsis
        )
    }
}

@Composable
private fun HomeAeroScopeBannerCard(
    report: AeroScopeEvaluation,
    onOpenReport: () -> Unit
) {
    val scoreColor = healthScoreColor(report.healthScore)
    Card(
        colors = CardDefaults.cardColors(containerColor = scoreColor.copy(alpha = 0.12f)),
        border = BorderStroke(1.5.dp, scoreColor.copy(alpha = 0.65f)),
        shape = RoundedCornerShape(12.dp),
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(12.dp))
            .clickable { onOpenReport() }
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(12.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = stringResource(R.string.home_aeroscope_ready_title, report.craftName),
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.ExtraBold,
                    color = scoreColor
                )
                Spacer(modifier = Modifier.height(3.dp))
                Text(
                    text = stringResource(
                        R.string.home_aeroscope_ready_sub,
                        report.healthScore,
                        report.overallGrade,
                        report.craftClass,
                        report.activeFlightSec
                    ),
                    style = MaterialTheme.typography.bodySmall,
                    color = AeroTextPrimary
                )
            }
            Spacer(modifier = Modifier.width(8.dp))
            Button(
                onClick = onOpenReport,
                shape = RoundedCornerShape(9.dp),
                colors = ButtonDefaults.buttonColors(
                    containerColor = scoreColor,
                    contentColor = Color(0xFF061018)
                ),
                contentPadding = PaddingValues(horizontal = 10.dp, vertical = 8.dp)
            ) {
                Icon(imageVector = Icons.Default.Analytics, contentDescription = null, modifier = Modifier.size(16.dp))
                Spacer(modifier = Modifier.width(5.dp))
                Text(
                    text = stringResource(R.string.btn_open_aeroscope_report),
                    style = MaterialTheme.typography.labelMedium,
                    fontWeight = FontWeight.ExtraBold
                )
            }
        }
    }
}

@Composable
private fun FcAndSourceSummaryCard(state: AeroTuneUiState) {
    val fc = state.fcCurrent
    val analysis = state.analysis

    Card(
        colors = CardDefaults.cardColors(containerColor = AeroSurfaceCard),
        border = BorderStroke(1.dp, AeroBorderSubtle),
        shape = RoundedCornerShape(12.dp),
        modifier = Modifier.fillMaxWidth()
    ) {
        Column(
            modifier = Modifier.padding(12.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = if (state.isUsbConnected) {
                        stringResource(
                            R.string.fc_strip_connected_title,
                            fc.craftName,
                            fc.variant,
                            fc.verMajor,
                            fc.verMinor,
                            fc.verPatch
                        )
                    } else {
                        stringResource(R.string.fc_strip_offline_title)
                    },
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.Bold,
                    color = if (state.isUsbConnected) AeroEmerald else AeroTextPrimary
                )

                val sourceBadge = if (state.activeSourceLabel.isNotEmpty()) {
                    stringResource(R.string.status_source_active, state.activeSourceLabel)
                } else {
                    stringResource(R.string.status_source_ready)
                }
                Text(
                    text = sourceBadge,
                    style = MaterialTheme.typography.labelSmall,
                    color = AeroCyan,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }

            if (state.isUsbConnected) {
                Text(
                    text = stringResource(
                        R.string.fc_strip_profile_pid,
                        fc.activePidProfile + 1,
                        fc.roll.p, fc.roll.i, fc.roll.d,
                        fc.pitch.p, fc.pitch.i, fc.pitch.d
                    ),
                    style = MaterialTheme.typography.bodySmall,
                    fontFamily = FontFamily.Monospace,
                    color = AeroTextPrimary
                )
                val flashText = if (fc.flashTotalBytes > 0L) {
                    val pct = ((fc.flashUsedBytes * 100L) / fc.flashTotalBytes).toInt().coerceIn(0, 100)
                    stringResource(
                        R.string.fc_strip_flash_usage,
                        FormatUtils.formatBytes(fc.flashUsedBytes),
                        FormatUtils.formatBytes(fc.flashTotalBytes),
                        pct
                    )
                } else {
                    stringResource(R.string.fc_strip_flash_unavailable)
                }
                Text(
                    text = flashText,
                    style = MaterialTheme.typography.bodySmall,
                    color = AeroTextSecondary
                )
            } else {
                Text(
                    text = stringResource(R.string.fc_strip_offline_subtitle),
                    style = MaterialTheme.typography.bodySmall,
                    color = AeroTextSecondary
                )
            }

            HorizontalDivider(color = AeroBorderSubtle)

            if (analysis.hasSession) {
                Text(
                    text = stringResource(
                        R.string.bbl_summary_stats,
                        analysis.validFrameCount,
                        analysis.sampleRateHz,
                        analysis.impactEventCount,
                        analysis.corruptFrameDrops
                    ),
                    style = MaterialTheme.typography.labelMedium,
                    color = AeroCyan
                )
            } else {
                Text(
                    text = stringResource(R.string.bbl_summary_empty),
                    style = MaterialTheme.typography.bodySmall,
                    color = AeroTextSecondary
                )
            }
        }
    }
}

@Composable
private fun FiveMetricsColumn(state: AeroTuneUiState) {
    val a = state.analysis

    MetricCard(
        title = stringResource(R.string.metric_1_title),
        valueText = stringResource(R.string.metric_1_value, a.maxRateDegSec),
        breakdownText = stringResource(
            R.string.metric_1_axis_breakdown,
            a.roll.maxRateDegSec,
            a.pitch.maxRateDegSec
        ),
        accentColor = AeroCyan
    )

    MetricCard(
        title = stringResource(R.string.metric_2_title),
        valueText = stringResource(R.string.metric_2_value, a.stepOvershootPct),
        breakdownText = stringResource(
            R.string.metric_2_axis_breakdown,
            a.roll.stepOvershootPct,
            a.roll.stepEventCount,
            a.pitch.stepOvershootPct,
            a.pitch.stepEventCount
        ),
        accentColor = if (a.stepOvershootPct > 12f) AeroAmber else AeroCyan
    )

    MetricCard(
        title = stringResource(R.string.metric_3_title),
        valueText = stringResource(R.string.metric_3_value, a.trackingDelayMs),
        breakdownText = stringResource(
            R.string.metric_3_axis_breakdown,
            a.roll.trackingDelayMs,
            a.pitch.trackingDelayMs
        ),
        accentColor = AeroCyan
    )

    MetricCard(
        title = stringResource(R.string.metric_4_title),
        valueText = stringResource(R.string.metric_4_value, a.propwashEnergyDb),
        breakdownText = stringResource(
            R.string.metric_4_axis_breakdown,
            a.roll.propwashEnergyDb,
            a.pitch.propwashEnergyDb
        ),
        accentColor = if (a.propwashEnergyDb >= 42f) AeroAmber else AeroCyan
    )

    val highNoise = a.isHighMotorNoiseLocked
    MetricCard(
        title = stringResource(R.string.metric_5_title),
        valueText = stringResource(R.string.metric_5_value, a.motorNoiseHighDb),
        breakdownText = stringResource(
            R.string.metric_5_axis_breakdown,
            a.roll.motorNoiseHighDb,
            a.pitch.motorNoiseHighDb
        ),
        accentColor = if (highNoise) AeroRed else AeroEmerald,
        badgeText = if (a.hasSession) {
            if (highNoise) {
                stringResource(R.string.metric_5_high_noise_badge)
            } else {
                stringResource(R.string.metric_5_clean_badge)
            }
        } else {
            null
        }
    )
}

@Composable
private fun MetricCard(
    title: String,
    valueText: String,
    breakdownText: String,
    accentColor: Color,
    badgeText: String? = null
) {
    Card(
        colors = CardDefaults.cardColors(containerColor = AeroSurfaceCard),
        border = BorderStroke(1.dp, AeroBorderSubtle),
        shape = RoundedCornerShape(12.dp),
        modifier = Modifier.fillMaxWidth()
    ) {
        Column(modifier = Modifier.padding(horizontal = 14.dp, vertical = 10.dp)) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = title,
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.SemiBold,
                    color = AeroTextPrimary,
                    modifier = Modifier.weight(1f)
                )
                Text(
                    text = valueText,
                    style = MaterialTheme.typography.titleMedium,
                    fontFamily = FontFamily.Monospace,
                    fontWeight = FontWeight.ExtraBold,
                    color = accentColor
                )
            }

            Spacer(modifier = Modifier.height(4.dp))

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = breakdownText,
                    style = MaterialTheme.typography.bodySmall,
                    fontFamily = FontFamily.Monospace,
                    color = AeroTextSecondary,
                    modifier = Modifier.weight(1f)
                )
                if (badgeText != null) {
                    Spacer(modifier = Modifier.width(8.dp))
                    Surface(
                        color = accentColor.copy(alpha = 0.16f),
                        shape = RoundedCornerShape(6.dp),
                        border = BorderStroke(1.dp, accentColor.copy(alpha = 0.5f))
                    ) {
                        Text(
                            text = badgeText,
                            style = MaterialTheme.typography.labelSmall,
                            fontWeight = FontWeight.Bold,
                            color = accentColor,
                            modifier = Modifier.padding(horizontal = 6.dp, vertical = 2.dp)
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun PrimaryActionsGrid(
    isBusy: Boolean,
    hasReport: Boolean,
    onReadFcUsb: () -> Unit,
    onOpenBblPicker: () -> Unit,
    onEraseFromHome: () -> Unit,
    onNextClicked: () -> Unit
) {
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            FieldActionButton(
                label = stringResource(R.string.btn_read_fc_usb),
                icon = Icons.Default.Usb,
                containerColor = Color(0xFF15803D),
                enabled = !isBusy,
                modifier = Modifier.weight(1f),
                onClick = onReadFcUsb
            )
            FieldActionButton(
                label = stringResource(R.string.btn_load_bbl),
                icon = Icons.Default.FolderOpen,
                containerColor = Color(0xFF0E7490),
                enabled = !isBusy,
                modifier = Modifier.weight(1f),
                onClick = onOpenBblPicker
            )
        }
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            FieldActionButton(
                label = stringResource(R.string.btn_erase_fc_flash),
                icon = Icons.Default.DeleteForever,
                containerColor = Color(0xFFB91C1C),
                enabled = !isBusy,
                modifier = Modifier.weight(1f),
                onClick = onEraseFromHome
            )
            FieldActionButton(
                label = if (hasReport) {
                    stringResource(R.string.btn_open_aeroscope_report)
                } else {
                    stringResource(R.string.btn_next_tune)
                },
                icon = if (hasReport) Icons.Default.Analytics else Icons.AutoMirrored.Filled.ArrowForward,
                containerColor = Color(0xFF1D4ED8),
                enabled = !isBusy,
                modifier = Modifier.weight(1f),
                onClick = onNextClicked
            )
        }
    }
}

@Composable
private fun FieldActionButton(
    label: String,
    icon: ImageVector,
    containerColor: Color,
    enabled: Boolean,
    modifier: Modifier = Modifier,
    onClick: () -> Unit
) {
    Button(
        onClick = onClick,
        enabled = enabled,
        shape = RoundedCornerShape(12.dp),
        colors = ButtonDefaults.buttonColors(
            containerColor = containerColor,
            contentColor = Color.White
        ),
        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 14.dp),
        modifier = modifier.heightIn(min = 56.dp)
    ) {
        Icon(
            imageVector = icon,
            contentDescription = null,
            modifier = Modifier.size(19.dp)
        )
        Spacer(modifier = Modifier.width(7.dp))
        Text(
            text = label,
            style = MaterialTheme.typography.labelLarge,
            fontWeight = FontWeight.Bold,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis
        )
    }
}

// =============================================================================
// STEP 1D: AeroScope V2 Evaluation Report Screen (Summary Cards + Touch Charts)
// =============================================================================

@Composable
private fun AeroScopeReportScreen(
    state: AeroTuneUiState,
    onSelectTab: (ReportTab) -> Unit,
    onSwitchLogIndex: (Int) -> Unit,
    onCopyText: (String) -> Unit,
    onShareHtmlReport: () -> Unit,
    onBackHome: () -> Unit,
    onProceedWizard: () -> Unit
) {
    val report = state.aeroScopeReport
    if (report == null) {
        Box(modifier = Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
            Text(text = stringResource(R.string.bbl_summary_empty), color = AeroTextSecondary)
        }
        return
    }

    Column(modifier = Modifier.fillMaxSize()) {
        // Multi-Log Selector Strip (visible when BBL has multiple flight segments)
        val validLogs = report.logs.filter { it.valid }
        if (validLogs.size > 1) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(AeroSurfaceElevated)
                    .horizontalScroll(rememberScrollState())
                    .padding(horizontal = 12.dp, vertical = 6.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                Text(
                    text = stringResource(R.string.report_multilog_label),
                    style = MaterialTheme.typography.labelMedium,
                    color = AeroCyan
                )
                validLogs.forEach { logItem ->
                    val selected = logItem.logIndex == report.selectedLogIndex
                    FilterChip(
                        selected = selected,
                        onClick = { onSwitchLogIndex(logItem.logIndex) },
                        enabled = !state.isBusy,
                        label = {
                            Text(
                                text = stringResource(
                                    R.string.report_multilog_item,
                                    logItem.logIndex,
                                    logItem.frameCount,
                                    logItem.durationSec
                                ),
                                style = MaterialTheme.typography.labelSmall
                            )
                        },
                        colors = FilterChipDefaults.filterChipColors(
                            selectedContainerColor = AeroCyan.copy(alpha = 0.22f),
                            selectedLabelColor = AeroCyan
                        )
                    )
                }
            }
        }

        // Dual Tab Bar: [診斷總覽] vs [互動圖表]
        TabRow(
            selectedTabIndex = if (state.reportTab == ReportTab.SUMMARY) 0 else 1,
            containerColor = AeroSurfaceCard,
            contentColor = AeroCyan
        ) {
            Tab(
                selected = state.reportTab == ReportTab.SUMMARY,
                onClick = { onSelectTab(ReportTab.SUMMARY) },
                text = {
                    Text(
                        text = stringResource(R.string.report_tab_summary),
                        fontWeight = FontWeight.Bold
                    )
                }
            )
            Tab(
                selected = state.reportTab == ReportTab.CHARTS,
                onClick = { onSelectTab(ReportTab.CHARTS) },
                text = {
                    Text(
                        text = stringResource(R.string.report_tab_charts),
                        fontWeight = FontWeight.Bold
                    )
                }
            )
        }

        // Main Content Pane
        Box(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth()
        ) {
            when (state.reportTab) {
                ReportTab.SUMMARY -> AeroScopeSummaryTab(
                    report = report,
                    onCopyText = onCopyText,
                    onShareHtmlReport = onShareHtmlReport
                )
                ReportTab.CHARTS -> AeroScopeInteractiveChartsTab(report = report)
            }
        }

        // Sticky Bottom Bar: [< 返回首頁] + [下一步：引導式融合調參 ->]
        Surface(
            color = AeroSurfaceCard,
            border = BorderStroke(1.dp, AeroBorderSubtle),
            modifier = Modifier.fillMaxWidth()
        ) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 14.dp, vertical = 10.dp),
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                OutlinedButton(
                    onClick = onBackHome,
                    shape = RoundedCornerShape(11.dp),
                    border = BorderStroke(1.dp, AeroBorderSubtle),
                    modifier = Modifier
                        .weight(0.38f)
                        .heightIn(min = 50.dp)
                ) {
                    Text(
                        text = stringResource(R.string.btn_back_home),
                        color = AeroTextPrimary,
                        maxLines = 1
                    )
                }
                Button(
                    onClick = onProceedWizard,
                    shape = RoundedCornerShape(11.dp),
                    colors = ButtonDefaults.buttonColors(
                        containerColor = Color(0xFF1D4ED8),
                        contentColor = Color.White
                    ),
                    modifier = Modifier
                        .weight(0.62f)
                        .heightIn(min = 50.dp)
                ) {
                    Text(
                        text = stringResource(R.string.btn_proceed_guided_tune),
                        fontWeight = FontWeight.ExtraBold,
                        maxLines = 1
                    )
                }
            }
        }
    }
}

@Composable
private fun AeroScopeSummaryTab(
    report: AeroScopeEvaluation,
    onCopyText: (String) -> Unit,
    onShareHtmlReport: () -> Unit
) {
    val scoreCol = healthScoreColor(report.healthScore)

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(14.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        // Health Score Hero Card
        Card(
            colors = CardDefaults.cardColors(containerColor = AeroSurfaceCard),
            border = BorderStroke(1.dp, scoreCol.copy(alpha = 0.6f)),
            shape = RoundedCornerShape(14.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(14.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Box(
                    contentAlignment = Alignment.Center,
                    modifier = Modifier
                        .size(72.dp)
                        .border(4.dp, scoreCol, CircleShape)
                        .background(AeroBgDeep, CircleShape)
                ) {
                    Column(horizontalAlignment = Alignment.CenterHorizontally) {
                        Text(
                            text = "${report.healthScore}",
                            style = MaterialTheme.typography.titleLarge,
                            fontWeight = FontWeight.ExtraBold,
                            color = scoreCol
                        )
                        Text(
                            text = stringResource(R.string.report_score_out_of),
                            style = MaterialTheme.typography.labelSmall,
                            color = AeroTextSecondary
                        )
                    }
                }
                Spacer(modifier = Modifier.width(14.dp))
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = "${report.craftName}  •  ${report.overallGrade}",
                        style = MaterialTheme.typography.titleMedium,
                        fontWeight = FontWeight.ExtraBold,
                        color = AeroTextPrimary
                    )
                    Spacer(modifier = Modifier.height(3.dp))
                    Text(
                        text = stringResource(
                            R.string.report_meta_line,
                            report.displayFileName,
                            report.firmware,
                            report.elapsedMs
                        ),
                        style = MaterialTheme.typography.bodySmall,
                        color = AeroTextSecondary
                    )
                    if (report.suspectMotorNote.isNotEmpty()) {
                        Spacer(modifier = Modifier.height(4.dp))
                        Text(
                            text = report.suspectMotorNote,
                            style = MaterialTheme.typography.labelSmall,
                            color = AeroAmber
                        )
                    }
                }
            }
        }

        // 2x3 Compact KPI Grid
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp), modifier = Modifier.fillMaxWidth()) {
            ReportKpiTile(
                label = stringResource(R.string.report_kpi_flight),
                value = stringResource(R.string.report_kpi_flight_val, report.activeFlightSec, report.totalDurationSec),
                modifier = Modifier.weight(1f)
            )
            ReportKpiTile(
                label = stringResource(R.string.report_kpi_class),
                value = stringResource(R.string.report_kpi_class_val, report.craftClass, report.sampleRateHz),
                modifier = Modifier.weight(1f)
            )
        }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp), modifier = Modifier.fillMaxWidth()) {
            val rpmText = if (report.hasErpm) {
                stringResource(R.string.report_kpi_motor_1p, report.median1PHz)
            } else {
                stringResource(R.string.report_kpi_motor_no_erpm)
            }
            ReportKpiTile(
                label = stringResource(R.string.report_kpi_motor_hf),
                value = stringResource(R.string.report_kpi_motor_hf_val, report.maxMotorHfPct, rpmText),
                modifier = Modifier.weight(1f)
            )
            ReportKpiTile(
                label = stringResource(R.string.report_kpi_delay),
                value = stringResource(
                    R.string.report_kpi_delay_val,
                    report.lowThrDelayMs,
                    report.midThrDelayMs,
                    report.highThrDelayMs
                ),
                modifier = Modifier.weight(1f)
            )
        }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp), modifier = Modifier.fillMaxWidth()) {
            ReportKpiTile(
                label = stringResource(R.string.report_kpi_step),
                value = stringResource(
                    R.string.report_kpi_step_val,
                    report.rollOs0Pct,
                    report.rollStepGrade,
                    report.pitchOs0Pct,
                    report.pitchStepGrade
                ),
                modifier = Modifier.weight(1f)
            )
            ReportKpiTile(
                label = stringResource(R.string.report_kpi_vib),
                value = report.dominantVibSource,
                modifier = Modifier.weight(1f)
            )
        }

        // Export / Copy Actions Row
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            OutlinedButton(
                onClick = { onCopyText(report.cliScript) },
                border = BorderStroke(1.dp, AeroBorderSubtle),
                modifier = Modifier.weight(1f)
            ) {
                Icon(imageVector = Icons.Default.ContentCopy, contentDescription = null, modifier = Modifier.size(16.dp))
                Spacer(modifier = Modifier.width(4.dp))
                Text(text = stringResource(R.string.btn_copy_cli), style = MaterialTheme.typography.labelMedium, color = AeroTextPrimary)
            }
            OutlinedButton(
                onClick = { onCopyText(report.compactJson) },
                border = BorderStroke(1.dp, AeroBorderSubtle),
                modifier = Modifier.weight(1f)
            ) {
                Text(text = stringResource(R.string.btn_copy_json), style = MaterialTheme.typography.labelMedium, color = AeroTextPrimary)
            }
            if (report.htmlReportFile != null) {
                OutlinedButton(
                    onClick = onShareHtmlReport,
                    border = BorderStroke(1.dp, AeroCyan.copy(alpha = 0.5f)),
                    modifier = Modifier.weight(1.2f)
                ) {
                    Icon(imageVector = Icons.Default.Share, contentDescription = null, tint = AeroCyan, modifier = Modifier.size(16.dp))
                    Spacer(modifier = Modifier.width(4.dp))
                    Text(
                        text = stringResource(R.string.btn_share_html),
                        style = MaterialTheme.typography.labelMedium,
                        color = AeroCyan,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
            }
        }

        // Findings List
        Text(
            text = stringResource(R.string.report_findings_header, report.findings.size),
            style = MaterialTheme.typography.titleSmall,
            fontWeight = FontWeight.ExtraBold,
            color = AeroCyan
        )

        report.findings.forEach { finding ->
            FindingCard(finding = finding)
        }

        // Objective Single-Priority CLI Reference Box
        Card(
            colors = CardDefaults.cardColors(containerColor = AeroSurfaceCard),
            border = BorderStroke(1.dp, AeroBorderSubtle),
            shape = RoundedCornerShape(12.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(
                modifier = Modifier.padding(12.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                Text(
                    text = stringResource(R.string.report_obj_cli_header),
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.Bold,
                    color = AeroTextPrimary
                )
                if (report.cliSuppressedReason.isNotEmpty()) {
                    Text(
                        text = report.cliSuppressedReason,
                        style = MaterialTheme.typography.bodySmall,
                        color = AeroAmber
                    )
                }
                Surface(
                    color = AeroBgDeep,
                    shape = RoundedCornerShape(8.dp),
                    border = BorderStroke(1.dp, AeroBorderSubtle),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Text(
                        text = report.cliScript.trim(),
                        style = MaterialTheme.typography.bodySmall,
                        fontFamily = FontFamily.Monospace,
                        color = AeroEmerald,
                        modifier = Modifier.padding(10.dp)
                    )
                }
            }
        }
    }
}

@Composable
private fun ReportKpiTile(
    label: String,
    value: String,
    modifier: Modifier = Modifier
) {
    Surface(
        color = AeroSurfaceCard,
        shape = RoundedCornerShape(10.dp),
        border = BorderStroke(1.dp, AeroBorderSubtle),
        modifier = modifier
    ) {
        Column(modifier = Modifier.padding(horizontal = 10.dp, vertical = 8.dp)) {
            Text(
                text = label,
                style = MaterialTheme.typography.labelSmall,
                color = AeroTextSecondary,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
            Spacer(modifier = Modifier.height(2.dp))
            Text(
                text = value,
                style = MaterialTheme.typography.bodyMedium,
                fontWeight = FontWeight.Bold,
                fontFamily = FontFamily.Monospace,
                color = AeroTextPrimary,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
        }
    }
}

@Composable
private fun FindingCard(finding: AeroScopeFinding) {
    val (sevCol, sevLabel) = when (finding.severity) {
        "Critical" -> AeroRed to stringResource(R.string.sev_critical)
        "Warn" -> AeroAmber to stringResource(R.string.sev_warn)
        "Pass" -> AeroEmerald to stringResource(R.string.sev_pass)
        else -> AeroCyan to stringResource(R.string.sev_info)
    }

    Card(
        colors = CardDefaults.cardColors(containerColor = AeroSurfaceCard),
        border = BorderStroke(1.dp, sevCol.copy(alpha = 0.45f)),
        shape = RoundedCornerShape(11.dp),
        modifier = Modifier.fillMaxWidth()
    ) {
        Column(
            modifier = Modifier.padding(12.dp),
            verticalArrangement = Arrangement.spacedBy(5.dp)
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Surface(
                    color = sevCol.copy(alpha = 0.18f),
                    shape = RoundedCornerShape(6.dp),
                    border = BorderStroke(1.dp, sevCol.copy(alpha = 0.55f))
                ) {
                    Text(
                        text = sevLabel,
                        style = MaterialTheme.typography.labelSmall,
                        fontWeight = FontWeight.ExtraBold,
                        color = sevCol,
                        modifier = Modifier.padding(horizontal = 6.dp, vertical = 2.dp)
                    )
                }
                Spacer(modifier = Modifier.width(8.dp))
                Text(
                    text = "[${finding.category}] ${finding.title}",
                    style = MaterialTheme.typography.bodyMedium,
                    fontWeight = FontWeight.Bold,
                    color = AeroTextPrimary
                )
            }
            Text(
                text = finding.evidence,
                style = MaterialTheme.typography.bodySmall,
                fontFamily = FontFamily.Monospace,
                color = AeroTextSecondary
            )
            Text(
                text = stringResource(R.string.report_finding_rec_prefix, finding.recommendation),
                style = MaterialTheme.typography.bodySmall,
                color = AeroCyan
            )
        }
    }
}

@SuppressLint("SetJavaScriptEnabled")
@Composable
private fun AeroScopeInteractiveChartsTab(report: AeroScopeEvaluation) {
    val htmlFile = report.htmlReportFile
    if (htmlFile == null || !htmlFile.exists()) {
        Box(modifier = Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
            Text(text = stringResource(R.string.bbl_summary_empty), color = AeroTextSecondary)
        }
        return
    }

    val targetUrl = "file://${htmlFile.absolutePath}"
    val targetKey = "$targetUrl?ts=${htmlFile.lastModified()}"
    AndroidView(
        modifier = Modifier.fillMaxSize(),
        factory = { ctx ->
            WebView(ctx).apply {
                setBackgroundColor(android.graphics.Color.parseColor("#090D14"))
                webViewClient = WebViewClient()
                settings.apply {
                    javaScriptEnabled = true
                    allowFileAccess = true
                    domStorageEnabled = false
                    cacheMode = WebSettings.LOAD_NO_CACHE
                    setSupportZoom(false)
                    builtInZoomControls = false
                    displayZoomControls = false
                    useWideViewPort = false
                    loadWithOverviewMode = false
                }
                tag = targetKey
                loadUrl(targetUrl)
            }
        },
        update = { webView ->
            if (webView.tag != targetKey) {
                webView.tag = targetKey
                webView.loadUrl(targetUrl)
            }
        }
    )
}

private fun healthScoreColor(score: Int): Color = when {
    score >= 90 -> AeroEmerald
    score >= 75 -> AeroCyan
    score >= 60 -> AeroAmber
    else -> AeroRed
}

// =============================================================================
// STEP 2: Confirm Flight Style
// =============================================================================

@Composable
private fun Step2FlightStyleContent(
    state: AeroTuneUiState,
    isWideScreen: Boolean,
    onSelectStyle: (FlightStyle) -> Unit,
    onBack: () -> Unit
) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp)
    ) {
        if (!state.analysis.hasSession && state.aeroScopeReport == null) {
            SafetyBanner(
                text = stringResource(R.string.msg_no_bbl_warning_banner),
                color = AeroAmber,
                icon = Icons.Default.Warning
            )
        }

        Text(
            text = stringResource(R.string.step2_question),
            style = MaterialTheme.typography.titleMedium,
            fontWeight = FontWeight.Bold,
            color = AeroTextPrimary
        )

        if (isWideScreen) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(14.dp)
            ) {
                WizardChoiceCard(
                    title = stringResource(R.string.style_cruise_title),
                    description = stringResource(R.string.style_cruise_desc),
                    accentColor = AeroCyan,
                    selected = state.selectedStyle == FlightStyle.CRUISE_GENTLE,
                    modifier = Modifier.weight(1f),
                    onClick = { onSelectStyle(FlightStyle.CRUISE_GENTLE) }
                )
                WizardChoiceCard(
                    title = stringResource(R.string.style_freestyle_title),
                    description = stringResource(R.string.style_freestyle_desc),
                    accentColor = Color(0xFFC084FC),
                    selected = state.selectedStyle == FlightStyle.FREESTYLE_HARD,
                    modifier = Modifier.weight(1f),
                    onClick = { onSelectStyle(FlightStyle.FREESTYLE_HARD) }
                )
            }
        } else {
            WizardChoiceCard(
                title = stringResource(R.string.style_cruise_title),
                description = stringResource(R.string.style_cruise_desc),
                accentColor = AeroCyan,
                selected = state.selectedStyle == FlightStyle.CRUISE_GENTLE,
                onClick = { onSelectStyle(FlightStyle.CRUISE_GENTLE) }
            )
            WizardChoiceCard(
                title = stringResource(R.string.style_freestyle_title),
                description = stringResource(R.string.style_freestyle_desc),
                accentColor = Color(0xFFC084FC),
                selected = state.selectedStyle == FlightStyle.FREESTYLE_HARD,
                onClick = { onSelectStyle(FlightStyle.FREESTYLE_HARD) }
            )
        }

        Spacer(modifier = Modifier.height(4.dp))
        OutlinedButton(
            onClick = onBack,
            shape = RoundedCornerShape(10.dp),
            border = BorderStroke(1.dp, AeroBorderSubtle)
        ) {
            Text(text = stringResource(R.string.btn_back), color = AeroTextPrimary)
        }
    }
}

// =============================================================================
// STEP 3: Pilot Feel Check (with Live AeroScope Objective Hint!)
// =============================================================================

@Composable
private fun Step3PilotFeelContent(
    state: AeroTuneUiState,
    isWideScreen: Boolean,
    onSelectFeel: (PilotFeel) -> Unit,
    onBack: () -> Unit
) {
    val a = state.analysis

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        Text(
            text = stringResource(R.string.step3_question),
            style = MaterialTheme.typography.titleMedium,
            fontWeight = FontWeight.Bold,
            color = AeroTextPrimary
        )

        if (state.fusedPrescription.pilotFeelHint.isNotEmpty()) {
            SafetyBanner(
                text = state.fusedPrescription.pilotFeelHint,
                color = if (state.aeroScopeReport?.mechanicalSevere == true) AeroRed else AeroCyan,
                icon = if (state.aeroScopeReport?.mechanicalSevere == true) Icons.Default.Warning else Icons.Default.Info
            )
        }

        Surface(
            color = AeroSurfaceElevated,
            shape = RoundedCornerShape(10.dp),
            border = BorderStroke(1.dp, AeroBorderSubtle),
            modifier = Modifier.fillMaxWidth()
        ) {
            Text(
                text = stringResource(
                    R.string.step3_context_strip,
                    a.stepOvershootPct,
                    a.trackingDelayMs,
                    a.propwashEnergyDb,
                    a.motorNoiseHighDb
                ),
                style = MaterialTheme.typography.bodySmall,
                fontFamily = FontFamily.Monospace,
                color = AeroTextSecondary,
                modifier = Modifier.padding(10.dp)
            )
        }

        if (isWideScreen) {
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                WizardChoiceCard(
                    title = stringResource(R.string.feel_bounceback_title),
                    description = stringResource(R.string.feel_bounceback_desc),
                    accentColor = Color(0xFFF97316),
                    selected = state.selectedFeel == PilotFeel.BOUNCE_BACK,
                    modifier = Modifier.weight(1f),
                    onClick = { onSelectFeel(PilotFeel.BOUNCE_BACK) }
                )
                WizardChoiceCard(
                    title = stringResource(R.string.feel_sloppy_title),
                    description = stringResource(R.string.feel_sloppy_desc),
                    accentColor = AeroCyan,
                    selected = state.selectedFeel == PilotFeel.SLOPPY_DELAY,
                    modifier = Modifier.weight(1f),
                    onClick = { onSelectFeel(PilotFeel.SLOPPY_DELAY) }
                )
            }
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                WizardChoiceCard(
                    title = stringResource(R.string.feel_propwash_title),
                    description = stringResource(R.string.feel_propwash_desc),
                    accentColor = AeroAmber,
                    selected = state.selectedFeel == PilotFeel.PROPWASH_BAD,
                    modifier = Modifier.weight(1f),
                    onClick = { onSelectFeel(PilotFeel.PROPWASH_BAD) }
                )
                WizardChoiceCard(
                    title = stringResource(R.string.feel_lockedin_title),
                    description = stringResource(R.string.feel_lockedin_desc),
                    accentColor = AeroEmerald,
                    selected = state.selectedFeel == PilotFeel.LOCKED_IN,
                    modifier = Modifier.weight(1f),
                    onClick = { onSelectFeel(PilotFeel.LOCKED_IN) }
                )
            }
        } else {
            WizardChoiceCard(
                title = stringResource(R.string.feel_bounceback_title),
                description = stringResource(R.string.feel_bounceback_desc),
                accentColor = Color(0xFFF97316),
                selected = state.selectedFeel == PilotFeel.BOUNCE_BACK,
                onClick = { onSelectFeel(PilotFeel.BOUNCE_BACK) }
            )
            WizardChoiceCard(
                title = stringResource(R.string.feel_sloppy_title),
                description = stringResource(R.string.feel_sloppy_desc),
                accentColor = AeroCyan,
                selected = state.selectedFeel == PilotFeel.SLOPPY_DELAY,
                onClick = { onSelectFeel(PilotFeel.SLOPPY_DELAY) }
            )
            WizardChoiceCard(
                title = stringResource(R.string.feel_propwash_title),
                description = stringResource(R.string.feel_propwash_desc),
                accentColor = AeroAmber,
                selected = state.selectedFeel == PilotFeel.PROPWASH_BAD,
                onClick = { onSelectFeel(PilotFeel.PROPWASH_BAD) }
            )
            WizardChoiceCard(
                title = stringResource(R.string.feel_lockedin_title),
                description = stringResource(R.string.feel_lockedin_desc),
                accentColor = AeroEmerald,
                selected = state.selectedFeel == PilotFeel.LOCKED_IN,
                onClick = { onSelectFeel(PilotFeel.LOCKED_IN) }
            )
        }

        OutlinedButton(
            onClick = onBack,
            shape = RoundedCornerShape(10.dp),
            border = BorderStroke(1.dp, AeroBorderSubtle)
        ) {
            Text(text = stringResource(R.string.btn_back), color = AeroTextPrimary)
        }
    }
}

// =============================================================================
// STEP 4: Motor Temperature Safety Lock
// =============================================================================

@Composable
private fun Step4MotorTempContent(
    state: AeroTuneUiState,
    isWideScreen: Boolean,
    onSelectTemp: (MotorTempState) -> Unit,
    onBack: () -> Unit
) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp)
    ) {
        Text(
            text = stringResource(R.string.step4_question),
            style = MaterialTheme.typography.titleMedium,
            fontWeight = FontWeight.Bold,
            color = AeroTextPrimary
        )

        if (isWideScreen) {
            Row(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                WizardChoiceCard(
                    title = stringResource(R.string.temp_cool_title),
                    description = stringResource(R.string.temp_cool_desc),
                    accentColor = AeroEmerald,
                    selected = state.selectedTemp == MotorTempState.COOL_WARM,
                    modifier = Modifier.weight(1f),
                    onClick = { onSelectTemp(MotorTempState.COOL_WARM) }
                )
                WizardChoiceCard(
                    title = stringResource(R.string.temp_hot_title),
                    description = stringResource(R.string.temp_hot_desc),
                    accentColor = AeroRed,
                    selected = state.selectedTemp == MotorTempState.HOT_LOCKED,
                    modifier = Modifier.weight(1f),
                    onClick = { onSelectTemp(MotorTempState.HOT_LOCKED) }
                )
            }
        } else {
            WizardChoiceCard(
                title = stringResource(R.string.temp_cool_title),
                description = stringResource(R.string.temp_cool_desc),
                accentColor = AeroEmerald,
                selected = state.selectedTemp == MotorTempState.COOL_WARM,
                onClick = { onSelectTemp(MotorTempState.COOL_WARM) }
            )
            WizardChoiceCard(
                title = stringResource(R.string.temp_hot_title),
                description = stringResource(R.string.temp_hot_desc),
                accentColor = AeroRed,
                selected = state.selectedTemp == MotorTempState.HOT_LOCKED,
                onClick = { onSelectTemp(MotorTempState.HOT_LOCKED) }
            )
        }

        OutlinedButton(
            onClick = onBack,
            shape = RoundedCornerShape(10.dp),
            border = BorderStroke(1.dp, AeroBorderSubtle)
        ) {
            Text(text = stringResource(R.string.btn_back), color = AeroTextPrimary)
        }
    }
}

@Composable
private fun WizardChoiceCard(
    title: String,
    description: String,
    accentColor: Color,
    selected: Boolean,
    modifier: Modifier = Modifier,
    onClick: () -> Unit
) {
    Card(
        colors = CardDefaults.cardColors(
            containerColor = if (selected) accentColor.copy(alpha = 0.14f) else AeroSurfaceCard
        ),
        border = BorderStroke(
            width = if (selected) 2.dp else 1.dp,
            color = if (selected) accentColor else AeroBorderSubtle
        ),
        shape = RoundedCornerShape(14.dp),
        modifier = modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(14.dp))
            .clickable { onClick() }
    ) {
        Column(
            modifier = Modifier.padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            Text(
                text = title,
                style = MaterialTheme.typography.titleMedium,
                fontWeight = FontWeight.ExtraBold,
                color = accentColor
            )
            Text(
                text = description,
                style = MaterialTheme.typography.bodyMedium,
                color = AeroTextPrimary
            )
        }
    }
}

// =============================================================================
// STEP 5: Unified Fused Prescription + Orthogonal Checkboxes + Atomic Write
// =============================================================================

@Composable
private fun Step5PrescriptionContent(
    state: AeroTuneUiState,
    isWideScreen: Boolean,
    onToggleOptionalParam: (String) -> Unit,
    onCopyCli: (String) -> Unit,
    onPrimaryAction: () -> Unit,
    onBack: () -> Unit,
    onRestart: () -> Unit
) {
    val fc = state.fcCurrent
    val fused = state.fusedPrescription
    val checked = state.checkedOptionalParams
    val mergedItems = fused.activeMergedItems(checked)
    val usePureMsp = fused.canExecuteViaPureMsp(checked)
    val mergedCliScript = fused.buildMergedCliPreview(fc.activePidProfile, checked)

    val styleLabel = when (state.selectedStyle) {
        FlightStyle.CRUISE_GENTLE -> stringResource(R.string.style_cruise_title)
        FlightStyle.FREESTYLE_HARD -> stringResource(R.string.style_freestyle_title)
    }
    val feelLabel = when (state.selectedFeel) {
        PilotFeel.BOUNCE_BACK -> stringResource(R.string.feel_bounceback_title)
        PilotFeel.SLOPPY_DELAY -> stringResource(R.string.feel_sloppy_title)
        PilotFeel.PROPWASH_BAD -> stringResource(R.string.feel_propwash_title)
        PilotFeel.LOCKED_IN -> stringResource(R.string.feel_lockedin_title)
    }
    val tempLabel = when (state.selectedTemp) {
        MotorTempState.COOL_WARM -> stringResource(R.string.temp_cool_title)
        MotorTempState.HOT_LOCKED -> stringResource(R.string.temp_hot_title)
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        // Target FC & Selection Summary Card
        Card(
            colors = CardDefaults.cardColors(containerColor = AeroSurfaceCard),
            border = BorderStroke(1.dp, AeroBorderSubtle),
            shape = RoundedCornerShape(12.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(
                modifier = Modifier.padding(14.dp),
                verticalArrangement = Arrangement.spacedBy(4.dp)
            ) {
                Text(
                    text = if (state.isUsbConnected) {
                        stringResource(
                            R.string.step5_profile_online,
                            fc.activePidProfile + 1,
                            fc.craftName
                        )
                    } else {
                        stringResource(R.string.step5_profile_offline)
                    },
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.ExtraBold,
                    color = if (state.isUsbConnected) AeroEmerald else AeroAmber
                )
                Text(
                    text = stringResource(
                        R.string.step5_selections_summary,
                        styleLabel,
                        feelLabel,
                        tempLabel
                    ),
                    style = MaterialTheme.typography.bodySmall,
                    color = AeroTextSecondary
                )
            }
        }

        // Root-Cause Diagnosis Hero Card
        if (fused.rootCauseTitle.isNotEmpty()) {
            Card(
                colors = CardDefaults.cardColors(containerColor = AeroSurfaceElevated),
                border = BorderStroke(1.dp, if (fused.hardwareGateBlocked) AeroRed else AeroCyan),
                shape = RoundedCornerShape(12.dp),
                modifier = Modifier.fillMaxWidth()
            ) {
                Column(
                    modifier = Modifier.padding(14.dp),
                    verticalArrangement = Arrangement.spacedBy(5.dp)
                ) {
                    Text(
                        text = fused.rootCauseTitle,
                        style = MaterialTheme.typography.titleSmall,
                        fontWeight = FontWeight.ExtraBold,
                        color = if (fused.hardwareGateBlocked) AeroRed else AeroCyan
                    )
                    Text(
                        text = fused.rootCauseDetail,
                        style = MaterialTheme.typography.bodySmall,
                        color = AeroTextPrimary
                    )
                }
            }
        }

        // Safety & Sliders Sync Banners
        fused.safetyBanners.forEach { banner ->
            SafetyBanner(
                text = banner.text,
                color = if (banner.isDanger) AeroRed else AeroAmber,
                icon = if (banner.isDanger) Icons.Default.Lock else Icons.Default.Info
            )
        }

        // Section A: Primary Core Prescription Items
        Card(
            colors = CardDefaults.cardColors(containerColor = AeroSurfaceCard),
            border = BorderStroke(1.dp, AeroCyan.copy(alpha = 0.45f)),
            shape = RoundedCornerShape(12.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(
                modifier = Modifier.padding(14.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                Text(
                    text = stringResource(R.string.step5_primary_section_title),
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.ExtraBold,
                    color = AeroCyan
                )
                HorizontalDivider(color = AeroBorderSubtle)
                if (fused.primaryItems.isEmpty()) {
                    Text(
                        text = stringResource(R.string.step5_primary_empty),
                        style = MaterialTheme.typography.bodySmall,
                        color = AeroTextSecondary
                    )
                } else {
                    fused.primaryItems.forEach { item ->
                        PrescriptionParamRow(item = item)
                    }
                }
            }
        }

        // Section B: Optional Orthogonal Items (with Checkboxes!)
        if (fused.optionalItems.isNotEmpty() && !fused.hardwareGateBlocked) {
            Card(
                colors = CardDefaults.cardColors(containerColor = AeroSurfaceCard),
                border = BorderStroke(1.dp, AeroBorderSubtle),
                shape = RoundedCornerShape(12.dp),
                modifier = Modifier.fillMaxWidth()
            ) {
                Column(
                    modifier = Modifier.padding(14.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    Text(
                        text = stringResource(R.string.step5_optional_section_title),
                        style = MaterialTheme.typography.titleSmall,
                        fontWeight = FontWeight.ExtraBold,
                        color = AeroAmber
                    )
                    HorizontalDivider(color = AeroBorderSubtle)
                    fused.optionalItems.forEach { item ->
                        val isChecked = item.parameter in checked
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(8.dp))
                                .clickable { onToggleOptionalParam(item.parameter) }
                                .padding(vertical = 4.dp),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Checkbox(
                                checked = isChecked,
                                onCheckedChange = { onToggleOptionalParam(item.parameter) },
                                colors = CheckboxDefaults.colors(checkedColor = AeroCyan)
                            )
                            Spacer(modifier = Modifier.width(6.dp))
                            Column(modifier = Modifier.weight(1f)) {
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    horizontalArrangement = Arrangement.SpaceBetween
                                ) {
                                    Text(
                                        text = item.parameter,
                                        style = MaterialTheme.typography.bodyMedium,
                                        fontFamily = FontFamily.Monospace,
                                        fontWeight = FontWeight.Bold,
                                        color = AeroTextPrimary
                                    )
                                    Text(
                                        text = stringResource(
                                            R.string.step5_param_change_format,
                                            item.currentValue,
                                            item.suggestedValue
                                        ),
                                        style = MaterialTheme.typography.bodyMedium,
                                        fontFamily = FontFamily.Monospace,
                                        fontWeight = FontWeight.ExtraBold,
                                        color = if (isChecked) AeroEmerald else AeroTextSecondary
                                    )
                                }
                                Text(
                                    text = item.reason,
                                    style = MaterialTheme.typography.bodySmall,
                                    color = AeroTextSecondary
                                )
                            }
                        }
                    }
                }
            }
        }

        // Roll / Pitch PID Table Preview
        Card(
            colors = CardDefaults.cardColors(containerColor = AeroSurfaceCard),
            border = BorderStroke(1.dp, AeroBorderSubtle),
            shape = RoundedCornerShape(12.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(
                modifier = Modifier.padding(14.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                val sliderTag = if (fused.slidersEnabled) {
                    stringResource(R.string.step5_pid_preview_slider_tag)
                } else {
                    ""
                }
                Text(
                    text = stringResource(R.string.step5_pid_preview_title, sliderTag),
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.Bold,
                    color = AeroTextPrimary
                )
                Row(modifier = Modifier.fillMaxWidth()) {
                    Text(
                        text = stringResource(R.string.pid_table_col_axis),
                        style = MaterialTheme.typography.labelMedium,
                        color = AeroTextSecondary,
                        modifier = Modifier.weight(0.7f)
                    )
                    Text(
                        text = stringResource(R.string.pid_table_col_current),
                        style = MaterialTheme.typography.labelMedium,
                        color = AeroTextSecondary,
                        modifier = Modifier.weight(1.15f)
                    )
                    Text(
                        text = stringResource(R.string.pid_table_col_proposed),
                        style = MaterialTheme.typography.labelMedium,
                        color = AeroCyan,
                        modifier = Modifier.weight(1.15f)
                    )
                }
                HorizontalDivider(color = AeroBorderSubtle)
                PidComparisonRow(
                    axisLabel = stringResource(R.string.pid_axis_roll),
                    curText = stringResource(R.string.pid_triplet_format, fused.curRoll.p, fused.curRoll.i, fused.curRoll.d),
                    newText = stringResource(R.string.pid_triplet_format, fused.newRoll.p, fused.newRoll.i, fused.newRoll.d),
                    changed = fused.curRoll != fused.newRoll
                )
                PidComparisonRow(
                    axisLabel = stringResource(R.string.pid_axis_pitch),
                    curText = stringResource(R.string.pid_triplet_format, fused.curPitch.p, fused.curPitch.i, fused.curPitch.d),
                    newText = stringResource(R.string.pid_triplet_format, fused.newPitch.p, fused.newPitch.i, fused.newPitch.d),
                    changed = fused.curPitch != fused.newPitch
                )
                if (fused.curDMinRoll > 0 || fused.curDMinPitch > 0) {
                    Text(
                        text = stringResource(
                            if (fused.usesDMax) R.string.pid_dmax_preview else R.string.pid_dmin_preview,
                            fused.curDMinRoll,
                            fused.curDMinPitch,
                            fused.newDMinRoll,
                            fused.newDMinPitch
                        ),
                        style = MaterialTheme.typography.bodySmall,
                        fontFamily = FontFamily.Monospace,
                        color = AeroTextSecondary
                    )
                }
                Text(
                    text = stringResource(
                        R.string.pid_delta_summary,
                        FormatUtils.formatDeltaPct(fused.curRoll.p, fused.newRoll.p),
                        FormatUtils.formatDeltaPct(fused.curRoll.i, fused.newRoll.i),
                        FormatUtils.formatDeltaPct(fused.curRoll.d, fused.newRoll.d),
                        FormatUtils.formatDeltaPct(fused.curPitch.p, fused.newPitch.p),
                        FormatUtils.formatDeltaPct(fused.curPitch.i, fused.newPitch.i),
                        FormatUtils.formatDeltaPct(fused.curPitch.d, fused.newPitch.d)
                    ),
                    style = MaterialTheme.typography.bodySmall,
                    fontFamily = FontFamily.Monospace,
                    color = AeroCyan
                )
            }
        }

        // Merged CLI Preview & Copy Block
        Card(
            colors = CardDefaults.cardColors(containerColor = AeroSurfaceCard),
            border = BorderStroke(1.dp, AeroBorderSubtle),
            shape = RoundedCornerShape(12.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(
                modifier = Modifier.padding(12.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        text = stringResource(R.string.step5_merged_cli_title),
                        style = MaterialTheme.typography.labelLarge,
                        fontWeight = FontWeight.Bold,
                        color = AeroTextPrimary
                    )
                    TextButton(onClick = { onCopyCli(mergedCliScript) }) {
                        Icon(imageVector = Icons.Default.ContentCopy, contentDescription = null, modifier = Modifier.size(15.dp))
                        Spacer(modifier = Modifier.width(4.dp))
                        Text(text = stringResource(R.string.btn_copy_cli), color = AeroCyan)
                    }
                }
                Surface(
                    color = AeroBgDeep,
                    shape = RoundedCornerShape(8.dp),
                    border = BorderStroke(1.dp, AeroBorderSubtle),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Text(
                        text = mergedCliScript.trim(),
                        style = MaterialTheme.typography.bodySmall,
                        fontFamily = FontFamily.Monospace,
                        color = AeroEmerald,
                        modifier = Modifier.padding(10.dp)
                    )
                }
                if (mergedItems.isNotEmpty()) {
                    Text(
                        text = if (usePureMsp) {
                            stringResource(R.string.step5_write_mode_msp)
                        } else {
                            stringResource(R.string.step5_write_mode_cli)
                        },
                        style = MaterialTheme.typography.labelSmall,
                        color = AeroTextSecondary
                    )
                }
            }
        }

        // Write / Connect Action Buttons
        val primaryLabel = if (state.isUsbConnected) {
            stringResource(R.string.btn_write_fc_profile, fc.activePidProfile + 1)
        } else {
            stringResource(R.string.btn_connect_fc_sync)
        }
        val primaryEnabled = !state.isBusy && (!state.isUsbConnected || (!fused.hardwareGateBlocked && mergedItems.isNotEmpty()))
        val primaryColor = if (state.isUsbConnected) Color(0xFF15803D) else Color(0xFF1D4ED8)

        if (isWideScreen) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                OutlinedButton(
                    onClick = onBack,
                    enabled = !state.isBusy,
                    shape = RoundedCornerShape(12.dp),
                    border = BorderStroke(1.dp, AeroBorderSubtle),
                    modifier = Modifier
                        .weight(0.5f)
                        .heightIn(min = 56.dp)
                ) {
                    Text(text = stringResource(R.string.btn_back), color = AeroTextPrimary)
                }
                OutlinedButton(
                    onClick = onRestart,
                    enabled = !state.isBusy,
                    shape = RoundedCornerShape(12.dp),
                    border = BorderStroke(1.dp, AeroBorderSubtle),
                    modifier = Modifier
                        .weight(0.6f)
                        .heightIn(min = 56.dp)
                ) {
                    Text(text = stringResource(R.string.btn_restart), color = AeroTextPrimary)
                }
                Button(
                    onClick = onPrimaryAction,
                    enabled = primaryEnabled,
                    shape = RoundedCornerShape(12.dp),
                    colors = ButtonDefaults.buttonColors(containerColor = primaryColor, contentColor = Color.White),
                    modifier = Modifier
                        .weight(1.3f)
                        .heightIn(min = 56.dp)
                ) {
                    Icon(imageVector = Icons.Default.Usb, contentDescription = null)
                    Spacer(modifier = Modifier.width(8.dp))
                    Text(text = primaryLabel, fontWeight = FontWeight.ExtraBold)
                }
            }
        } else {
            Button(
                onClick = onPrimaryAction,
                enabled = primaryEnabled,
                shape = RoundedCornerShape(12.dp),
                colors = ButtonDefaults.buttonColors(containerColor = primaryColor, contentColor = Color.White),
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(min = 56.dp)
            ) {
                Icon(imageVector = Icons.Default.Usb, contentDescription = null)
                Spacer(modifier = Modifier.width(8.dp))
                Text(
                    text = primaryLabel,
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.ExtraBold
                )
            }
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                OutlinedButton(
                    onClick = onBack,
                    enabled = !state.isBusy,
                    shape = RoundedCornerShape(12.dp),
                    border = BorderStroke(1.dp, AeroBorderSubtle),
                    modifier = Modifier
                        .weight(1f)
                        .heightIn(min = 48.dp)
                ) {
                    Text(text = stringResource(R.string.btn_back), color = AeroTextPrimary)
                }
                OutlinedButton(
                    onClick = onRestart,
                    enabled = !state.isBusy,
                    shape = RoundedCornerShape(12.dp),
                    border = BorderStroke(1.dp, AeroBorderSubtle),
                    modifier = Modifier
                        .weight(1f)
                        .heightIn(min = 48.dp)
                ) {
                    Text(text = stringResource(R.string.btn_restart), color = AeroTextPrimary)
                }
            }
        }
    }
}

@Composable
private fun PrescriptionParamRow(item: PrescriptionChangeItem) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 3.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(
                text = item.parameter,
                style = MaterialTheme.typography.bodyMedium,
                fontFamily = FontFamily.Monospace,
                fontWeight = FontWeight.Bold,
                color = AeroTextPrimary
            )
            Text(
                text = stringResource(R.string.step5_param_change_format, item.currentValue, item.suggestedValue),
                style = MaterialTheme.typography.bodyMedium,
                fontFamily = FontFamily.Monospace,
                fontWeight = FontWeight.ExtraBold,
                color = AeroEmerald
            )
        }
        Text(
            text = item.reason,
            style = MaterialTheme.typography.bodySmall,
            color = AeroTextSecondary
        )
    }
}

@Composable
private fun PidComparisonRow(
    axisLabel: String,
    curText: String,
    newText: String,
    changed: Boolean
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(
            text = axisLabel,
            style = MaterialTheme.typography.titleSmall,
            fontWeight = FontWeight.ExtraBold,
            color = AeroTextPrimary,
            modifier = Modifier.weight(0.7f)
        )
        Text(
            text = curText,
            style = MaterialTheme.typography.titleMedium,
            fontFamily = FontFamily.Monospace,
            color = AeroTextSecondary,
            modifier = Modifier.weight(1.15f)
        )
        Text(
            text = newText,
            style = MaterialTheme.typography.titleMedium,
            fontFamily = FontFamily.Monospace,
            fontWeight = FontWeight.ExtraBold,
            color = if (changed) AeroEmerald else AeroTextPrimary,
            modifier = Modifier.weight(1.15f)
        )
    }
}

@Composable
private fun SafetyBanner(
    text: String,
    color: Color,
    icon: ImageVector
) {
    Surface(
        color = color.copy(alpha = 0.14f),
        shape = RoundedCornerShape(10.dp),
        border = BorderStroke(1.dp, color.copy(alpha = 0.6f)),
        modifier = Modifier.fillMaxWidth()
    ) {
        Row(
            modifier = Modifier.padding(12.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Icon(
                imageVector = icon,
                contentDescription = null,
                tint = color,
                modifier = Modifier.size(20.dp)
            )
            Spacer(modifier = Modifier.width(10.dp))
            Text(
                text = text,
                style = MaterialTheme.typography.bodySmall,
                fontWeight = FontWeight.SemiBold,
                color = AeroTextPrimary
            )
        }
    }
}

// =============================================================================
// MODALS: Progress, Step 1B Erase Confirm/Countdown, .BBL Picker, Diagnostics
// =============================================================================

@Composable
private fun TransferProgressDialog(progress: TransferProgressState) {
    AlertDialog(
        onDismissRequest = {},
        containerColor = AeroSurfaceCard,
        title = {
            Text(
                text = if (progress.isFromUsb) {
                    stringResource(R.string.progress_reading_bbl_title, progress.protocolLabel)
                } else {
                    stringResource(R.string.progress_parsing_bbl_title)
                },
                style = MaterialTheme.typography.titleMedium,
                fontWeight = FontWeight.Bold,
                color = AeroCyan
            )
        },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                if (progress.totalBytes > 0L) {
                    LinearProgressIndicator(
                        progress = { progress.progressFraction },
                        color = AeroEmerald,
                        trackColor = AeroSurfaceElevated,
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(10.dp)
                            .clip(RoundedCornerShape(5.dp))
                    )
                    Text(
                        text = stringResource(
                            R.string.progress_bytes_format,
                            progress.progressPercent,
                            FormatUtils.formatBytes(progress.currentBytes),
                            FormatUtils.formatBytes(progress.totalBytes)
                        ),
                        style = MaterialTheme.typography.bodyMedium,
                        fontFamily = FontFamily.Monospace,
                        fontWeight = FontWeight.Bold,
                        color = AeroTextPrimary
                    )
                } else {
                    LinearProgressIndicator(
                        color = AeroCyan,
                        trackColor = AeroSurfaceElevated,
                        modifier = Modifier.fillMaxWidth()
                    )
                    if (progress.isFromUsb) {
                        Text(
                            text = stringResource(R.string.progress_connecting_fc),
                            style = MaterialTheme.typography.bodyMedium,
                            color = AeroTextPrimary
                        )
                    }
                }

                if (progress.currentBytes > 0L) {
                    Text(
                        text = stringResource(
                            R.string.progress_speed_format,
                            progress.speedKbps,
                            progress.validFramesSoFar
                        ),
                        style = MaterialTheme.typography.bodySmall,
                        fontFamily = FontFamily.Monospace,
                        color = AeroTextSecondary
                    )
                }

                Text(
                    text = stringResource(R.string.progress_keep_connected_hint),
                    style = MaterialTheme.typography.labelSmall,
                    color = AeroAmber
                )
            }
        },
        confirmButton = {}
    )
}

@Composable
private fun Step1BEraseDialog(
    state: AeroTuneUiState,
    eraseState: EraseDialogState,
    onConfirmErase: () -> Unit,
    onDismiss: () -> Unit
) {
    AlertDialog(
        onDismissRequest = {
            if (!eraseState.isErasing) onDismiss()
        },
        containerColor = AeroSurfaceCard,
        title = {
            val titleText = when {
                eraseState.isErasing -> stringResource(R.string.erase_running_title, eraseState.elapsedSec)
                eraseState.isEraseCompleted -> stringResource(R.string.erase_done_title)
                eraseState.fromHome -> stringResource(R.string.dialog_erase_from_home_title)
                else -> stringResource(R.string.dialog_erase_after_backup_title)
            }
            val titleColor = when {
                eraseState.isEraseCompleted -> AeroEmerald
                eraseState.isErasing -> AeroAmber
                else -> AeroTextPrimary
            }
            Text(
                text = titleText,
                style = MaterialTheme.typography.titleMedium,
                fontWeight = FontWeight.ExtraBold,
                color = titleColor
            )
        },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                when {
                    eraseState.isErasing -> {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            CircularProgressIndicator(
                                color = AeroAmber,
                                strokeWidth = 3.dp,
                                modifier = Modifier.size(24.dp)
                            )
                            Spacer(modifier = Modifier.width(12.dp))
                            Text(
                                text = if (eraseState.flashReadyObserved) {
                                    stringResource(R.string.erase_running_status_verifying)
                                } else {
                                    stringResource(R.string.erase_running_status_busy)
                                },
                                style = MaterialTheme.typography.bodyMedium,
                                color = AeroTextPrimary
                            )
                        }
                        SafetyBanner(
                            text = stringResource(R.string.erase_running_warning),
                            color = AeroRed,
                            icon = Icons.Default.Warning
                        )
                    }

                    eraseState.isEraseCompleted -> {
                        SafetyBanner(
                            text = stringResource(R.string.erase_done_message),
                            color = AeroEmerald,
                            icon = Icons.Default.CheckCircle
                        )
                    }

                    else -> {
                        if (!eraseState.fromHome) {
                            if (eraseState.savedFileName.isNotEmpty()) {
                                Text(
                                    text = stringResource(R.string.dialog_erase_saved_path, eraseState.savedFileName),
                                    style = MaterialTheme.typography.bodySmall,
                                    fontFamily = FontFamily.Monospace,
                                    color = AeroEmerald
                                )
                            }
                            Text(
                                text = stringResource(
                                    R.string.dialog_erase_parsed_summary,
                                    state.analysis.validFrameCount,
                                    state.analysis.maxRateDegSec,
                                    eraseState.lastDownloadSpeedKbps
                                ),
                                style = MaterialTheme.typography.bodySmall,
                                color = AeroTextPrimary
                            )
                            state.aeroScopeReport?.let { rep ->
                                Text(
                                    text = stringResource(
                                        R.string.dialog_erase_aeroscope_score,
                                        rep.healthScore,
                                        rep.overallGrade
                                    ),
                                    style = MaterialTheme.typography.bodySmall,
                                    fontWeight = FontWeight.Bold,
                                    color = AeroCyan
                                )
                            }
                        } else {
                            if (state.isUsbConnected) {
                                Text(
                                    text = stringResource(
                                        R.string.dialog_erase_fc_used,
                                        FormatUtils.formatBytes(state.fcCurrent.flashUsedBytes)
                                    ),
                                    style = MaterialTheme.typography.bodyMedium,
                                    color = AeroCyan
                                )
                            } else {
                                Text(
                                    text = stringResource(R.string.dialog_erase_fc_connect_hint),
                                    style = MaterialTheme.typography.bodySmall,
                                    color = AeroTextSecondary
                                )
                            }
                        }

                        Text(
                            text = stringResource(R.string.dialog_erase_prompt),
                            style = MaterialTheme.typography.bodyMedium,
                            fontWeight = FontWeight.SemiBold,
                            color = AeroAmber
                        )
                    }
                }
            }
        },
        dismissButton = {
            if (!eraseState.isErasing && !eraseState.isEraseCompleted) {
                OutlinedButton(
                    onClick = onDismiss,
                    border = BorderStroke(1.dp, AeroBorderSubtle)
                ) {
                    Text(
                        text = if (eraseState.fromHome) {
                            stringResource(R.string.btn_cancel)
                        } else {
                            stringResource(R.string.btn_keep_bbl_view_report)
                        },
                        color = AeroTextPrimary
                    )
                }
            }
        },
        confirmButton = {
            if (eraseState.isEraseCompleted) {
                Button(
                    onClick = onDismiss,
                    colors = ButtonDefaults.buttonColors(containerColor = AeroEmerald, contentColor = Color.Black)
                ) {
                    Text(
                        text = if (eraseState.autoOpenReportOnDismiss) {
                            stringResource(R.string.btn_done)
                        } else {
                            stringResource(R.string.btn_done_home)
                        },
                        fontWeight = FontWeight.Bold
                    )
                }
            } else if (!eraseState.isErasing) {
                Button(
                    onClick = onConfirmErase,
                    colors = ButtonDefaults.buttonColors(containerColor = AeroRed, contentColor = Color.White)
                ) {
                    Text(text = stringResource(R.string.btn_confirm_erase), fontWeight = FontWeight.Bold)
                }
            }
        }
    )
}

@Composable
private fun LoadBblPickerDialog(
    backups: List<SavedBblEntry>,
    onBrowseDevice: () -> Unit,
    onSelectBackup: (SavedBblEntry) -> Unit,
    onShareBackup: (SavedBblEntry) -> Unit,
    onDeleteBackup: (SavedBblEntry) -> Unit,
    onDismiss: () -> Unit
) {
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = AeroSurfaceCard,
        title = {
            Text(
                text = stringResource(R.string.picker_title),
                style = MaterialTheme.typography.titleMedium,
                fontWeight = FontWeight.ExtraBold,
                color = AeroTextPrimary
            )
        },
        text = {
            Column(
                modifier = Modifier.fillMaxWidth(),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Button(
                    onClick = onBrowseDevice,
                    colors = ButtonDefaults.buttonColors(
                        containerColor = Color(0xFF0E7490),
                        contentColor = Color.White
                    ),
                    shape = RoundedCornerShape(10.dp),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Icon(imageVector = Icons.Default.FolderOpen, contentDescription = null)
                    Spacer(modifier = Modifier.width(8.dp))
                    Text(
                        text = stringResource(R.string.picker_browse_device_btn),
                        fontWeight = FontWeight.Bold
                    )
                }

                Text(
                    text = stringResource(R.string.picker_history_header),
                    style = MaterialTheme.typography.labelMedium,
                    color = AeroCyan
                )

                if (backups.isEmpty()) {
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(vertical = 18.dp),
                        contentAlignment = Alignment.Center
                    ) {
                        Text(
                            text = stringResource(R.string.picker_empty_history),
                            style = MaterialTheme.typography.bodySmall,
                            color = AeroTextSecondary
                        )
                    }
                } else {
                    LazyColumn(
                        modifier = Modifier
                            .fillMaxWidth()
                            .heightIn(max = 320.dp),
                        verticalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        items(backups, key = { it.fileName }) { item ->
                            Surface(
                                color = AeroSurfaceElevated,
                                shape = RoundedCornerShape(10.dp),
                                border = BorderStroke(1.dp, AeroBorderSubtle),
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .clip(RoundedCornerShape(10.dp))
                                    .clickable { onSelectBackup(item) }
                            ) {
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .padding(horizontal = 12.dp, vertical = 8.dp),
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    Column(modifier = Modifier.weight(1f)) {
                                        Text(
                                            text = item.fileName,
                                            style = MaterialTheme.typography.bodyMedium,
                                            fontWeight = FontWeight.Bold,
                                            color = AeroTextPrimary,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis
                                        )
                                        Text(
                                            text = stringResource(
                                                R.string.picker_item_meta,
                                                FormatUtils.formatBytes(item.sizeBytes),
                                                FormatUtils.formatTimestamp(item.lastModifiedMillis)
                                            ),
                                            style = MaterialTheme.typography.labelSmall,
                                            color = AeroTextSecondary
                                        )
                                    }
                                    IconButton(onClick = { onShareBackup(item) }) {
                                        Icon(
                                            imageVector = Icons.Default.Share,
                                            contentDescription = stringResource(R.string.action_share_file),
                                            tint = AeroCyan,
                                            modifier = Modifier.size(19.dp)
                                        )
                                    }
                                    IconButton(onClick = { onDeleteBackup(item) }) {
                                        Icon(
                                            imageVector = Icons.Default.Delete,
                                            contentDescription = stringResource(R.string.action_delete_file),
                                            tint = AeroRed,
                                            modifier = Modifier.size(19.dp)
                                        )
                                    }
                                }
                            }
                        }
                    }
                }
            }
        },
        confirmButton = {
            TextButton(onClick = onDismiss) {
                Text(text = stringResource(R.string.btn_close), color = AeroCyan)
            }
        }
    )
}

@Composable
private fun DiagnosticLogsDialog(
    logs: List<String>,
    onCopy: () -> Unit,
    onExport: () -> Unit,
    onClear: () -> Unit,
    onDismiss: () -> Unit
) {
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = AeroSurfaceCard,
        title = {
            Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                Text(
                    text = stringResource(R.string.logs_sheet_title),
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.ExtraBold,
                    color = AeroTextPrimary
                )
                Text(
                    text = stringResource(
                        R.string.logs_version_header,
                        BuildConfig.VERSION_NAME,
                        BuildConfig.VERSION_CODE
                    ),
                    style = MaterialTheme.typography.labelSmall,
                    fontFamily = FontFamily.Monospace,
                    color = AeroTextSecondary
                )
            }
        },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Surface(
                    color = AeroBgDeep,
                    shape = RoundedCornerShape(8.dp),
                    border = BorderStroke(1.dp, AeroBorderSubtle),
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(300.dp)
                ) {
                    if (logs.isEmpty()) {
                        Box(contentAlignment = Alignment.Center, modifier = Modifier.fillMaxSize()) {
                            Text(
                                text = stringResource(R.string.logs_empty),
                                style = MaterialTheme.typography.bodySmall,
                                color = AeroTextSecondary
                            )
                        }
                    } else {
                        LazyColumn(
                            contentPadding = PaddingValues(8.dp),
                            verticalArrangement = Arrangement.spacedBy(4.dp)
                        ) {
                            items(logs) { line ->
                                Text(
                                    text = line,
                                    style = MaterialTheme.typography.labelSmall,
                                    fontFamily = FontFamily.Monospace,
                                    color = AeroTextPrimary
                                )
                            }
                        }
                    }
                }

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    OutlinedButton(
                        onClick = onCopy,
                        border = BorderStroke(1.dp, AeroBorderSubtle),
                        modifier = Modifier.weight(1f)
                    ) {
                        Text(text = stringResource(R.string.btn_copy_logs), color = AeroTextPrimary)
                    }
                    OutlinedButton(
                        onClick = onClear,
                        border = BorderStroke(1.dp, AeroBorderSubtle),
                        modifier = Modifier.weight(1f)
                    ) {
                        Text(text = stringResource(R.string.btn_clear_logs), color = AeroTextSecondary)
                    }
                }

                Button(
                    onClick = onExport,
                    colors = ButtonDefaults.buttonColors(containerColor = Color(0xFF0E7490), contentColor = Color.White),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Icon(imageVector = Icons.Default.Share, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(modifier = Modifier.width(8.dp))
                    Text(text = stringResource(R.string.btn_export_logs), fontWeight = FontWeight.Bold)
                }
            }
        },
        confirmButton = {
            TextButton(onClick = onDismiss) {
                Text(text = stringResource(R.string.btn_close), color = AeroCyan)
            }
        }
    )
}

@Composable
private fun AboutAppDialog(
    onCopyRepoUrl: (String) -> Unit,
    onDismiss: () -> Unit
) {
    val repoUrl = stringResource(R.string.about_repo_url)
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = AeroSurfaceCard,
        title = {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Icon(
                    imageVector = Icons.Default.Info,
                    contentDescription = null,
                    tint = AeroCyan,
                    modifier = Modifier.size(20.dp)
                )
                Spacer(modifier = Modifier.width(8.dp))
                Text(
                    text = stringResource(R.string.about_title),
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.ExtraBold,
                    color = AeroTextPrimary
                )
            }
        },
        text = {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Surface(
                    color = AeroSurfaceElevated,
                    shape = RoundedCornerShape(10.dp),
                    border = BorderStroke(1.dp, AeroBorderSubtle),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Column(
                        modifier = Modifier.padding(12.dp),
                        verticalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        AboutInfoRow(
                            label = stringResource(R.string.about_version_label),
                            value = stringResource(
                                R.string.about_version_value,
                                BuildConfig.VERSION_NAME,
                                BuildConfig.VERSION_CODE
                            ),
                            valueColor = AeroCyan,
                            monospace = true
                        )
                        HorizontalDivider(color = AeroBorderSubtle)
                        AboutInfoRow(
                            label = stringResource(R.string.about_engine_label),
                            value = stringResource(R.string.about_engine_value)
                        )
                        HorizontalDivider(color = AeroBorderSubtle)
                        AboutInfoRow(
                            label = stringResource(R.string.about_offline_label),
                            value = stringResource(R.string.about_offline_value),
                            valueColor = AeroEmerald
                        )
                        HorizontalDivider(color = AeroBorderSubtle)
                        AboutInfoRow(
                            label = stringResource(R.string.about_license_label),
                            value = stringResource(R.string.about_license_value)
                        )
                    }
                }

                Text(
                    text = stringResource(R.string.about_third_party_note),
                    style = MaterialTheme.typography.bodySmall,
                    color = AeroTextSecondary
                )

                Surface(
                    color = AeroBgDeep,
                    shape = RoundedCornerShape(10.dp),
                    border = BorderStroke(1.dp, AeroBorderSubtle),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Column(
                        modifier = Modifier.padding(12.dp),
                        verticalArrangement = Arrangement.spacedBy(6.dp)
                    ) {
                        Text(
                            text = stringResource(R.string.about_repo_label),
                            style = MaterialTheme.typography.labelMedium,
                            fontWeight = FontWeight.Bold,
                            color = AeroCyan
                        )
                        Text(
                            text = repoUrl,
                            style = MaterialTheme.typography.bodySmall,
                            fontFamily = FontFamily.Monospace,
                            color = AeroTextPrimary
                        )
                        OutlinedButton(
                            onClick = { onCopyRepoUrl(repoUrl) },
                            border = BorderStroke(1.dp, AeroCyan.copy(alpha = 0.5f)),
                            modifier = Modifier.fillMaxWidth()
                        ) {
                            Icon(
                                imageVector = Icons.Default.ContentCopy,
                                contentDescription = null,
                                tint = AeroCyan,
                                modifier = Modifier.size(16.dp)
                            )
                            Spacer(modifier = Modifier.width(6.dp))
                            Text(
                                text = stringResource(R.string.btn_copy_repo_url),
                                color = AeroCyan,
                                fontWeight = FontWeight.Bold
                            )
                        }
                    }
                }
            }
        },
        confirmButton = {
            TextButton(onClick = onDismiss) {
                Text(text = stringResource(R.string.btn_close), color = AeroCyan)
            }
        }
    )
}

@Composable
private fun AboutInfoRow(
    label: String,
    value: String,
    valueColor: Color = AeroTextPrimary,
    monospace: Boolean = false
) {
    Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
        Text(
            text = label,
            style = MaterialTheme.typography.labelSmall,
            color = AeroTextSecondary
        )
        Text(
            text = value,
            style = MaterialTheme.typography.bodySmall,
            fontFamily = if (monospace) FontFamily.Monospace else FontFamily.Default,
            fontWeight = FontWeight.SemiBold,
            color = valueColor
        )
    }
}
