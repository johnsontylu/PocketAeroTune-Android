package com.aerotune.pocket.usb

import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.hardware.usb.UsbConstants
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbManager
import android.os.Build
import android.os.SystemClock
import androidx.core.content.ContextCompat
import com.aerotune.pocket.data.BblStorageRepository
import com.aerotune.pocket.data.DiagnosticLogger
import com.aerotune.pocket.jni.AeroTuneNative
import com.aerotune.pocket.model.AxisPid
import com.aerotune.pocket.model.BlackboxAnalysisResult
import com.aerotune.pocket.model.FlightControllerInfo
import com.aerotune.pocket.model.PrescriptionChangeItem
import com.hoho.android.usbserial.driver.CdcAcmSerialDriver
import com.hoho.android.usbserial.driver.ProbeTable
import com.hoho.android.usbserial.driver.UsbSerialDriver
import com.hoho.android.usbserial.driver.UsbSerialPort
import com.hoho.android.usbserial.driver.UsbSerialProber
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import java.io.File
import java.io.IOException
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.Locale
import kotlin.math.max
import kotlin.math.min

class FcUsbSerialManager(
    private val context: Context,
    private val logger: DiagnosticLogger
) {
    sealed interface ConnectOutcome {
        data class Connected(val deviceSummary: String) : ConnectOutcome
        data object NoDeviceFound : ConnectOutcome
        data object PermissionDenied : ConnectOutcome
        data class OpenError(val reason: String) : ConnectOutcome
    }

    sealed interface CliApplyOutcome {
        data class Success(val appliedCount: Int, val profileNumber: Int) : CliApplyOutcome
        data class AbortedRollback(val reason: String) : CliApplyOutcome
        data object ConnectionFailed : CliApplyOutcome
    }

    data class BackupSessionSummary(
        val savedFileName: String,
        val savedInternalFile: File?,
        val bytesDownloaded: Long,
        val elapsedMs: Long,
        val speedKbps: Float,
        val protocolUsed: String,
        val analysis: BlackboxAnalysisResult,
        val updatedFc: FlightControllerInfo
    )

    private val usbManager = context.getSystemService(Context.USB_SERVICE) as UsbManager
    private val ioMutex = Mutex()

    private var activePort: UsbSerialPort? = null
    private var activeDeviceId: Int = -1
    private var activeDeviceSummary: String = ""

    private val _isPortConnected = MutableStateFlow(false)
    val isPortConnected: StateFlow<Boolean> = _isPortConnected.asStateFlow()

    private val _usbCandidatePresent = MutableStateFlow(false)
    val usbCandidatePresent: StateFlow<Boolean> = _usbCandidatePresent.asStateFlow()

    private val customProber: UsbSerialProber by lazy {
        val table = ProbeTable()
        table.addProduct(0x0483, 0x5740, CdcAcmSerialDriver::class.java) // STM32 F4/F7/H7/G4 VCP
        table.addProduct(0x2E3C, 0x5740, CdcAcmSerialDriver::class.java) // Artery AT32F435 VCP
        table.addProduct(0x28E9, 0x018A, CdcAcmSerialDriver::class.java) // GigaDevice GD32 VCP
        table.addProduct(0x1209, 0x5741, CdcAcmSerialDriver::class.java) // Cleanflight / Betaflight PID
        table.addProduct(0x314B, 0x0106, CdcAcmSerialDriver::class.java) // Geehy APM32 VCP
        UsbSerialProber(table)
    }

    private val attachDetachReceiver = object : BroadcastReceiver() {
        override fun onReceive(ctx: Context?, intent: Intent?) {
            when (intent?.action) {
                UsbManager.ACTION_USB_DEVICE_ATTACHED -> {
                    refreshCandidatePresence()
                    logger.log("USB", "偵測到 USB 裝置插入事件。")
                }
                UsbManager.ACTION_USB_DEVICE_DETACHED -> {
                    val dev: UsbDevice? = extractUsbDevice(intent)
                    refreshCandidatePresence()
                    if (dev == null || dev.deviceId == activeDeviceId) {
                        logger.log("USB", "飛控 USB 裝置已拔除。")
                        closePortInternal()
                    }
                }
            }
        }
    }

    private var receiverRegistered = false

    fun startMonitoring() {
        if (!receiverRegistered) {
            val filter = IntentFilter().apply {
                addAction(UsbManager.ACTION_USB_DEVICE_ATTACHED)
                addAction(UsbManager.ACTION_USB_DEVICE_DETACHED)
            }
            ContextCompat.registerReceiver(
                context,
                attachDetachReceiver,
                filter,
                ContextCompat.RECEIVER_NOT_EXPORTED
            )
            receiverRegistered = true
        }
        refreshCandidatePresence()
    }

    fun stopMonitoring() {
        if (receiverRegistered) {
            try {
                context.unregisterReceiver(attachDetachReceiver)
            } catch (_: Exception) {
            }
            receiverRegistered = false
        }
        closePortInternal()
    }

    fun refreshCandidatePresence() {
        _usbCandidatePresent.value = findCandidateDriver() != null
    }

    private fun findCandidateDriver(): UsbSerialDriver? {
        val defaultDrivers = UsbSerialProber.getDefaultProber().findAllDrivers(usbManager)
        if (defaultDrivers.isNotEmpty()) return defaultDrivers.first()

        val customDrivers = customProber.findAllDrivers(usbManager)
        if (customDrivers.isNotEmpty()) return customDrivers.first()

        for (device in usbManager.deviceList.values) {
            var hasCdc = device.deviceClass == UsbConstants.USB_CLASS_COMM
            for (i in 0 until device.interfaceCount) {
                val intf = device.getInterface(i)
                if (intf.interfaceClass == UsbConstants.USB_CLASS_COMM ||
                    intf.interfaceClass == UsbConstants.USB_CLASS_CDC_DATA
                ) {
                    hasCdc = true
                    break
                }
            }
            if (hasCdc) {
                return CdcAcmSerialDriver(device)
            }
        }
        return null
    }

    suspend fun ensureConnected(): ConnectOutcome = withContext(Dispatchers.IO) {
        ioMutex.withLock {
            ensureConnectedLocked()
        }
    }

    private suspend fun ensureConnectedLocked(): ConnectOutcome {
        if (activePort != null && _isPortConnected.value) {
            return ConnectOutcome.Connected(activeDeviceSummary)
        }

        val driver = findCandidateDriver()
        if (driver == null) {
            logger.log("USB", "找不到相容飛控 VCP/UART 裝置 (目前系統共 ${usbManager.deviceList.size} 個 USB 裝置)。")
            return ConnectOutcome.NoDeviceFound
        }

        val device = driver.device
        val vidPid = String.format(Locale.US, "%04X:%04X", device.vendorId, device.productId)
        val prodName = device.productName?.trim()?.takeIf { it.isNotEmpty() } ?: "USB Serial"
        logger.log("USB", "發現候選飛控裝置：$prodName ($vidPid)")

        if (!usbManager.hasPermission(device)) {
            val granted = requestUsbPermissionSuspend(device)
            if (!granted) {
                logger.log("USB", "使用者未授予 USB 權限 ($vidPid)。")
                return ConnectOutcome.PermissionDenied
            }
        }

        val connection = usbManager.openDevice(device)
        if (connection == null) {
            logger.log("USB", "usbManager.openDevice($vidPid) 傳回 null。")
            return ConnectOutcome.OpenError("openDevice failed")
        }

        val port = driver.ports.firstOrNull()
        if (port == null) {
            connection.close()
            return ConnectOutcome.OpenError("No serial port on driver")
        }

        return try {
            port.open(connection)
            port.setParameters(
                115200,
                8,
                UsbSerialPort.STOPBITS_1,
                UsbSerialPort.PARITY_NONE
            )
            try {
                port.dtr = true
                port.rts = true
            } catch (e: Exception) {
                logger.log("USB", "設定 DTR/RTS 備註：${e.message}")
            }
            delay(80)
            drainInputLocked(port)

            activePort = port
            activeDeviceId = device.deviceId
            activeDeviceSummary = "$prodName ($vidPid)"
            _isPortConnected.value = true
            logger.log("USB", "已開啟序列埠 $activeDeviceSummary @ 115200 8N1 (DTR=1, RTS=1)")
            ConnectOutcome.Connected(activeDeviceSummary)
        } catch (e: Exception) {
            logger.log("USB", "開啟序列埠失敗：${e.message}")
            try {
                port.close()
            } catch (_: Exception) {
            }
            ConnectOutcome.OpenError(e.message ?: "Serial open exception")
        }
    }

    private suspend fun requestUsbPermissionSuspend(device: UsbDevice): Boolean {
        val deferred = CompletableDeferred<Boolean>()
        val receiver = object : BroadcastReceiver() {
            override fun onReceive(ctx: Context?, intent: Intent?) {
                if (intent?.action == ACTION_USB_PERMISSION) {
                    val granted = intent.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED, false)
                    if (!deferred.isCompleted) {
                        deferred.complete(granted)
                    }
                }
            }
        }

        val filter = IntentFilter(ACTION_USB_PERMISSION)
        ContextCompat.registerReceiver(
            context,
            receiver,
            filter,
            ContextCompat.RECEIVER_EXPORTED
        )

        return try {
            val explicitIntent = Intent(ACTION_USB_PERMISSION).apply {
                setPackage(context.packageName)
            }
            val flags = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                PendingIntent.FLAG_MUTABLE or PendingIntent.FLAG_UPDATE_CURRENT
            } else {
                PendingIntent.FLAG_UPDATE_CURRENT
            }
            val pendingIntent = PendingIntent.getBroadcast(context, 0, explicitIntent, flags)
            usbManager.requestPermission(device, pendingIntent)
            withTimeoutOrNull(25_000L) { deferred.await() } ?: false
        } finally {
            try {
                context.unregisterReceiver(receiver)
            } catch (_: Exception) {
            }
        }
    }

    fun disconnect() {
        closePortInternal()
    }

    private fun closePortInternal() {
        val p = activePort
        activePort = null
        activeDeviceId = -1
        activeDeviceSummary = ""
        _isPortConnected.value = false
        if (p != null) {
            try {
                p.close()
            } catch (_: Exception) {
            }
        }
    }

    private fun drainInputLocked(port: UsbSerialPort) {
        val tmp = ByteArray(1024)
        try {
            var loops = 0
            while (loops < 6) {
                val n = port.read(tmp, 15)
                if (n <= 0) break
                loops++
            }
        } catch (_: Exception) {
        }
    }

    // =========================================================================
    // Unified MSPv1 (incl. Jumbo 255) & MSPv2 ($X> / $X! + CRC8-DVB-S2) Engine
    // =========================================================================

    private data class MspReply(
        val ok: Boolean,
        val isErrorFrame: Boolean = false,
        val payload: ByteArray = ByteArray(0)
    )

    private enum class ParseState {
        IDLE,
        HEADER_PROTO,
        HEADER_DIR,
        V1_SIZE,
        V1_CMD,
        V1_JUMBO_L,
        V1_JUMBO_H,
        V2_FLAGS,
        V2_CMD_L,
        V2_CMD_H,
        V2_SIZE_L,
        V2_SIZE_H,
        PAYLOAD,
        CRC
    }

    private val usbReadScratch = ByteArray(4096)
    private val mspPayloadBuf = ByteArray(MAX_MSP_RX_PAYLOAD)

    private fun exchangeMspLocked(
        useV2: Boolean,
        cmd: Int,
        txPayload: ByteArray?,
        timeoutMs: Long
    ): MspReply {
        val port = activePort ?: return MspReply(ok = false)
        val txPacket = if (useV2) {
            AeroTuneNative.nativeBuildMspV2Packet(cmd, txPayload)
        } else {
            AeroTuneNative.nativeBuildMspV1Packet(cmd, txPayload)
        }

        try {
            port.write(txPacket, min(timeoutMs.toInt(), 1000))
        } catch (e: IOException) {
            logger.log("MSP", "USB 寫入失敗 (cmd=$cmd)：${e.message}")
            closePortInternal()
            return MspReply(ok = false)
        } catch (e: Exception) {
            logger.log("MSP", "USB 寫入例外 (cmd=$cmd)：${e.message}")
            return MspReply(ok = false)
        }

        var state = ParseState.IDLE
        var isV2Frame = false
        var curIsError = false
        var curSize = 0
        var curCmd = 0
        var curCrc = 0
        var curIdx = 0

        val deadline = SystemClock.elapsedRealtime() + timeoutMs
        while (SystemClock.elapsedRealtime() < deadline) {
            val remaining = (deadline - SystemClock.elapsedRealtime()).toInt().coerceAtLeast(10)
            val nRead = try {
                port.read(usbReadScratch, min(remaining, 120))
            } catch (e: IOException) {
                logger.log("MSP", "USB 讀取失敗 (cmd=$cmd)：${e.message}")
                closePortInternal()
                return MspReply(ok = false)
            } catch (e: Exception) {
                return MspReply(ok = false)
            }

            if (nRead <= 0) continue

            for (i in 0 until nRead) {
                val b = usbReadScratch[i].toInt() and 0xFF
                when (state) {
                    ParseState.IDLE -> {
                        if (b == '$'.code) state = ParseState.HEADER_PROTO
                    }
                    ParseState.HEADER_PROTO -> {
                        when (b) {
                            'M'.code -> {
                                isV2Frame = false
                                state = ParseState.HEADER_DIR
                            }
                            'X'.code -> {
                                isV2Frame = true
                                state = ParseState.HEADER_DIR
                            }
                            '$'.code -> Unit
                            else -> state = ParseState.IDLE
                        }
                    }
                    ParseState.HEADER_DIR -> {
                        if (b == '>'.code || b == '!'.code) {
                            curIsError = (b == '!'.code)
                            curIdx = 0
                            if (isV2Frame) {
                                curCrc = 0
                                state = ParseState.V2_FLAGS
                            } else {
                                state = ParseState.V1_SIZE
                            }
                        } else if (b == '$'.code) {
                            state = ParseState.HEADER_PROTO
                        } else {
                            state = ParseState.IDLE
                        }
                    }
                    ParseState.V1_SIZE -> {
                        curSize = b
                        curCrc = b
                        curIdx = 0
                        state = ParseState.V1_CMD
                    }
                    ParseState.V1_CMD -> {
                        curCmd = b
                        curCrc = curCrc xor b
                        state = if (curSize == 255) {
                            ParseState.V1_JUMBO_L
                        } else if (curSize > 0) {
                            ParseState.PAYLOAD
                        } else {
                            ParseState.CRC
                        }
                    }
                    ParseState.V1_JUMBO_L -> {
                        curSize = b
                        curCrc = curCrc xor b
                        state = ParseState.V1_JUMBO_H
                    }
                    ParseState.V1_JUMBO_H -> {
                        curSize = curSize or (b shl 8)
                        curCrc = curCrc xor b
                        state = if (curSize > MAX_MSP_RX_PAYLOAD) {
                            ParseState.IDLE
                        } else if (curSize > 0) {
                            ParseState.PAYLOAD
                        } else {
                            ParseState.CRC
                        }
                    }
                    ParseState.V2_FLAGS -> {
                        curCrc = AeroTuneNative.nativeCrc8DvbS2(0, b)
                        state = ParseState.V2_CMD_L
                    }
                    ParseState.V2_CMD_L -> {
                        curCmd = b
                        curCrc = AeroTuneNative.nativeCrc8DvbS2(curCrc, b)
                        state = ParseState.V2_CMD_H
                    }
                    ParseState.V2_CMD_H -> {
                        curCmd = curCmd or (b shl 8)
                        curCrc = AeroTuneNative.nativeCrc8DvbS2(curCrc, b)
                        state = ParseState.V2_SIZE_L
                    }
                    ParseState.V2_SIZE_L -> {
                        curSize = b
                        curCrc = AeroTuneNative.nativeCrc8DvbS2(curCrc, b)
                        state = ParseState.V2_SIZE_H
                    }
                    ParseState.V2_SIZE_H -> {
                        curSize = curSize or (b shl 8)
                        curCrc = AeroTuneNative.nativeCrc8DvbS2(curCrc, b)
                        curIdx = 0
                        state = if (curSize > MAX_MSP_RX_PAYLOAD) {
                            ParseState.IDLE
                        } else if (curSize > 0) {
                            ParseState.PAYLOAD
                        } else {
                            ParseState.CRC
                        }
                    }
                    ParseState.PAYLOAD -> {
                        if (curIdx < MAX_MSP_RX_PAYLOAD) {
                            mspPayloadBuf[curIdx] = b.toByte()
                        }
                        curIdx++
                        curCrc = if (isV2Frame) {
                            AeroTuneNative.nativeCrc8DvbS2(curCrc, b)
                        } else {
                            curCrc xor b
                        }
                        if (curIdx >= curSize) {
                            state = ParseState.CRC
                        }
                    }
                    ParseState.CRC -> {
                        state = ParseState.IDLE
                        if (curCrc == b && curCmd == cmd) {
                            if (curIsError) {
                                logger.log("MSP", "飛控回傳 MSP 錯誤幀 (!) cmd=$cmd")
                                return MspReply(ok = false, isErrorFrame = true)
                            }
                            val copyLen = min(curSize, MAX_MSP_RX_PAYLOAD)
                            return MspReply(
                                ok = true,
                                isErrorFrame = false,
                                payload = mspPayloadBuf.copyOfRange(0, copyLen)
                            )
                        }
                    }
                }
            }
        }
        return MspReply(ok = false)
    }

    // =========================================================================
    // High-level Flight Controller Operations
    // =========================================================================

    suspend fun queryFcStatus(baseState: FlightControllerInfo = FlightControllerInfo()): FlightControllerInfo? =
        withContext(Dispatchers.IO) {
            ioMutex.withLock {
                if (ensureConnectedLocked() !is ConnectOutcome.Connected) {
                    return@withLock null
                }
                queryFcStatusLocked(baseState)
            }
        }

    private fun queryFcStatusLocked(baseState: FlightControllerInfo): FlightControllerInfo? {
        var variant = baseState.variant
        var verMajor = baseState.verMajor
        var verMinor = baseState.verMinor
        var verPatch = baseState.verPatch
        var craftName = "BBL"
        var activeProfile = baseState.activePidProfile
        var roll = baseState.roll
        var pitch = baseState.pitch
        var yaw = baseState.yaw
        var flashReady = false
        var flashTotal = 0L
        var flashUsed = 0L
        var pidOk = false

        val varReply = exchangeMspLocked(false, AeroTuneNative.MSP_FC_VARIANT, null, 300)
        if (varReply.ok && varReply.payload.size >= 4) {
            variant = String(varReply.payload, 0, 4, Charsets.US_ASCII)
        }

        val verReply = exchangeMspLocked(false, AeroTuneNative.MSP_FC_VERSION, null, 300)
        if (verReply.ok && verReply.payload.size >= 3) {
            verMajor = verReply.payload[0].toInt() and 0xFF
            verMinor = verReply.payload[1].toInt() and 0xFF
            verPatch = verReply.payload[2].toInt() and 0xFF
        }

        val nameReply = exchangeMspLocked(false, AeroTuneNative.MSP_NAME, null, 300)
        craftName = if (nameReply.ok) {
            AeroTuneNative.nativeSanitizeCraftName(nameReply.payload)
        } else {
            "BBL"
        }

        val statusReply = exchangeMspLocked(false, AeroTuneNative.MSP_STATUS, null, 300)
        if (statusReply.ok && statusReply.payload.size >= 11) {
            activeProfile = statusReply.payload[10].toInt() and 0x03
        }

        val pidReply = exchangeMspLocked(false, AeroTuneNative.MSP_PID, null, 350)
        if (pidReply.ok && pidReply.payload.size >= 9) {
            val p = pidReply.payload
            roll = roll.copy(
                p = p[0].toInt() and 0xFF,
                i = p[1].toInt() and 0xFF,
                d = p[2].toInt() and 0xFF
            )
            pitch = pitch.copy(
                p = p[3].toInt() and 0xFF,
                i = p[4].toInt() and 0xFF,
                d = p[5].toInt() and 0xFF
            )
            yaw = yaw.copy(
                p = p[6].toInt() and 0xFF,
                i = p[7].toInt() and 0xFF,
                d = p[8].toInt() and 0xFF
            )
            pidOk = true
        }

        val dfReply = exchangeMspLocked(false, AeroTuneNative.MSP_DATAFLASH_SUMMARY, null, 350)
        if (dfReply.ok && dfReply.payload.size >= 13) {
            val bb = ByteBuffer.wrap(dfReply.payload).order(ByteOrder.LITTLE_ENDIAN)
            flashReady = (dfReply.payload[0].toInt() and 0x01) != 0
            flashTotal = bb.getInt(5).toLong() and 0xFFFFFFFFL
            flashUsed = bb.getInt(9).toLong() and 0xFFFFFFFFL
        }

        if (!pidOk) {
            logger.log("MSP", "queryFcStatus 失敗：未收到有效 MSP_PID 回應。")
            return null
        }

        val updated = FlightControllerInfo(
            connected = true,
            variant = variant,
            verMajor = verMajor,
            verMinor = verMinor,
            verPatch = verPatch,
            roll = roll,
            pitch = pitch,
            yaw = yaw,
            flashTotalBytes = flashTotal,
            flashUsedBytes = flashUsed,
            flashReady = flashReady,
            activePidProfile = activeProfile,
            craftName = craftName,
            usbDeviceSummary = activeDeviceSummary
        )
        logger.log(
            "MSP",
            "機型=${updated.craftName} (${updated.variant} ${updated.verMajor}.${updated.verMinor}.${updated.verPatch}) " +
                "Prof=#${updated.activePidProfile + 1} R=${roll.p}/${roll.i}/${roll.d} P=${pitch.p}/${pitch.i}/${pitch.d} " +
                "Flash=${flashUsed / 1024}KB/${flashTotal / 1024}KB (ready=$flashReady)"
        )
        return updated
    }

    suspend fun backupAndAnalyzeBlackbox(
        analyzerHandle: Long,
        storageRepo: BblStorageRepository,
        baseFc: FlightControllerInfo,
        onProgress: (currentBytes: Long, totalBytes: Long, speedKbps: Float, protocolLabel: String, validFrames: Int) -> Unit
    ): BackupSessionSummary? = withContext(Dispatchers.IO) {
        ioMutex.withLock {
            if (ensureConnectedLocked() !is ConnectOutcome.Connected) {
                return@withLock null
            }

            AeroTuneNative.nativeResetAnalyzer(analyzerHandle)
            val fc = queryFcStatusLocked(baseFc) ?: return@withLock null

            val maxFullBblBytes = 128L * 1024L * 1024L
            val totalBytes = when {
                fc.flashUsedBytes <= 0L -> 64L * 1024L
                fc.flashUsedBytes > maxFullBblBytes -> maxFullBblBytes
                else -> fc.flashUsedBytes
            }

            val fileName = storageRepo.allocateNextFileName(fc.craftName)
            val writer = storageRepo.createSessionWriter(fileName)

            var useV2 = true
            var maxChunk = 4096
            var addr = 0L
            var retryTotal = 0
            val tStartMs = SystemClock.elapsedRealtime()
            var lastProgMs = 0L

            try {
                while (addr < totalBytes) {
                    var reqChunk = min(maxChunk.toLong(), totalBytes - addr).toInt()
                    var reply: MspReply? = null

                    for (attempt in 0 until 3) {
                        val r = if (useV2) {
                            val req = ByteArray(7)
                            putInt32LE(req, 0, addr.toInt())
                            putInt16LE(req, 4, reqChunk)
                            req[6] = 0 // allowCompression = 0
                            exchangeMspLocked(true, AeroTuneNative.MSP_DATAFLASH_READ, req, 900)
                        } else {
                            val req = ByteArray(6)
                            putInt32LE(req, 0, addr.toInt())
                            putInt16LE(req, 4, reqChunk)
                            exchangeMspLocked(false, AeroTuneNative.MSP_DATAFLASH_READ, req, 500)
                        }

                        if (r.ok && r.payload.size > 4) {
                            val respAddr = getUInt32LE(r.payload, 0)
                            if (respAddr == addr) {
                                reply = r
                                break
                            }
                        }

                        retryTotal++
                        if (useV2 && addr == 0L && attempt == 1) {
                            useV2 = false
                            maxChunk = 240
                            reqChunk = min(maxChunk.toLong(), totalBytes - addr).toInt()
                            logger.log("BBL", "MSPv2 4KB 首包無回應，自動降級為 MSPv1 (240B)")
                        }
                    }

                    val validReply = reply
                    if (validReply == null) {
                        logger.log("BBL", "讀取逾時中止 addr=$addr / $totalBytes (useV2=$useV2)")
                        break
                    }

                    val rxBytes = validReply.payload
                    val rxLen = rxBytes.size
                    if (rxLen <= 4) break

                    var payloadOffset = 4
                    var dataLen = rxLen - 4
                    if (rxLen >= 7) {
                        val reportedSize = (rxBytes[4].toInt() and 0xFF) or ((rxBytes[5].toInt() and 0xFF) shl 8)
                        if (reportedSize + 7 == rxLen) {
                            payloadOffset = 7
                            dataLen = reportedSize
                        }
                    }
                    if (dataLen <= 0) break

                    writer.writeChunk(rxBytes, payloadOffset, dataLen)
                    AeroTuneNative.nativeFeedChunk(analyzerHandle, rxBytes, payloadOffset, dataLen)
                    addr += dataLen.toLong()

                    val nowMs = SystemClock.elapsedRealtime()
                    if (nowMs - lastProgMs >= 200L || addr >= totalBytes) {
                        lastProgMs = nowMs
                        val dtSec = max(1L, nowMs - tStartMs) / 1000f
                        val kbps = (addr / 1024f) / dtSec
                        val proto = if (useV2) "MSPv2-4K" else "MSPv1-240B"
                        val framesSoFar = AeroTuneNative.nativeGetValidFrameCount(analyzerHandle)
                        onProgress(addr, totalBytes, kbps, proto, framesSoFar)
                    }
                }
            } catch (e: Exception) {
                logger.log("BBL", "下載過程發生例外：${e.message}")
            }

            val savedFile = writer.finishAndExport()
            val elapsedMs = max(1L, SystemClock.elapsedRealtime() - tStartMs)
            val speedKbps = (addr / 1024f) / (elapsedMs / 1000f)
            val protoLabel = if (useV2) "MSPv2-4K" else "MSPv1-240B"
            val analysis = AeroTuneNative.finalizeToModel(analyzerHandle)

            logger.log(
                "BBL",
                "下載完成：$addr / $totalBytes B，耗時 ${String.format(Locale.US, "%.1f", elapsedMs / 1000f)}s " +
                    "(${String.format(Locale.US, "%.1f", speedKbps)} KB/s, $protoLabel, retries=$retryTotal, " +
                    "validFrames=${analysis.validFrameCount}, 檔案=${savedFile?.name ?: "none"})"
            )

            if (addr <= 0L && savedFile == null) {
                return@withLock null
            }

            BackupSessionSummary(
                savedFileName = savedFile?.name ?: "",
                savedInternalFile = savedFile,
                bytesDownloaded = addr,
                elapsedMs = elapsedMs,
                speedKbps = speedKbps,
                protocolUsed = protoLabel,
                analysis = analysis,
                updatedFc = fc
            )
        }
    }

    suspend fun eraseBlackboxFlashWithWait(
        baseFc: FlightControllerInfo,
        maxWaitMs: Long = 60_000L,
        onProgress: (elapsedSec: Int, flashReady: Boolean) -> Unit
    ): Pair<Boolean, FlightControllerInfo?> = withContext(Dispatchers.IO) {
        ioMutex.withLock {
            if (ensureConnectedLocked() !is ConnectOutcome.Connected) {
                return@withLock false to null
            }

            var fc = queryFcStatusLocked(baseFc) ?: baseFc
            logger.log(
                "ERASE",
                "抹除前檢查：ready=${fc.flashReady} used=${fc.flashUsedBytes} total=${fc.flashTotalBytes}"
            )
            if (fc.flashReady && fc.flashUsedBytes == 0L && fc.flashTotalBytes > 0L) {
                logger.log("ERASE", "Flash 已經是空的。")
                return@withLock true to fc
            }

            val tEraseStart = SystemClock.elapsedRealtime()
            val eraseReply = exchangeMspLocked(false, AeroTuneNative.MSP_DATAFLASH_ERASE, null, 5000)
            var ackOk = eraseReply.ok
            logger.log(
                "ERASE",
                "MSP_DATAFLASH_ERASE ack=$ackOk rejected=${eraseReply.isErrorFrame} dt=${SystemClock.elapsedRealtime() - tEraseStart}ms"
            )
            if (eraseReply.isErrorFrame) {
                return@withLock false to fc
            }

            val t0 = SystemClock.elapsedRealtime()
            var lastSec = -1
            var retriedErase = false
            delay(500)

            while (SystemClock.elapsedRealtime() - t0 < maxWaitMs) {
                if (!_isPortConnected.value) {
                    return@withLock false to null
                }

                val elapsedMs = SystemClock.elapsedRealtime() - t0
                val sec = (elapsedMs / 1000L).toInt()
                val sumReply = exchangeMspLocked(false, AeroTuneNative.MSP_DATAFLASH_SUMMARY, null, 500)

                if (sumReply.ok && sumReply.payload.size >= 13) {
                    val bb = ByteBuffer.wrap(sumReply.payload).order(ByteOrder.LITTLE_ENDIAN)
                    val ready = (sumReply.payload[0].toInt() and 0x01) != 0
                    val total = bb.getInt(5).toLong() and 0xFFFFFFFFL
                    val used = bb.getInt(9).toLong() and 0xFFFFFFFFL
                    fc = fc.copy(
                        flashReady = ready,
                        flashTotalBytes = total,
                        flashUsedBytes = used
                    )

                    if (sec != lastSec) {
                        lastSec = sec
                        onProgress(sec, ready)
                    }

                    if (ready && used == 0L && (ackOk || elapsedMs >= 800L)) {
                        logger.log("ERASE", "抹除完成，耗時 ${elapsedMs}ms (ready=$ready used=$used)")
                        return@withLock true to fc
                    }

                    if (!ackOk && !retriedErase && ready && used > 0L && elapsedMs >= 3000L) {
                        retriedErase = true
                        logger.log("ERASE", "3 秒未啟動抹除，補送一次 MSP_DATAFLASH_ERASE...")
                        val retryReply = exchangeMspLocked(false, AeroTuneNative.MSP_DATAFLASH_ERASE, null, 3000)
                        ackOk = retryReply.ok
                        if (retryReply.isErrorFrame) {
                            return@withLock false to fc
                        }
                    }
                } else {
                    if (sec != lastSec) {
                        lastSec = sec
                        onProgress(sec, false)
                    }
                }
                delay(400)
            }

            logger.log("ERASE", "抹除等待逾時 (${SystemClock.elapsedRealtime() - t0}ms)")
            false to fc
        }
    }

    suspend fun writePidOnly(proposed: FlightControllerInfo): FlightControllerInfo? =
        withContext(Dispatchers.IO) {
            ioMutex.withLock {
                if (ensureConnectedLocked() !is ConnectOutcome.Connected) {
                    return@withLock null
                }

                val readReply = exchangeMspLocked(false, AeroTuneNative.MSP_PID, null, 350)
                if (!readReply.ok || readReply.payload.size < 9) {
                    logger.log("MSP", "writePidOnly 中止：無法讀取現有 MSP_PID。")
                    return@withLock null
                }

                val pidPayload = if (readReply.payload.size >= 30) {
                    readReply.payload.copyOf()
                } else {
                    ByteArray(30).also { readReply.payload.copyInto(it) }
                }

                pidPayload[0] = proposed.roll.p.toByte()
                pidPayload[1] = proposed.roll.i.toByte()
                pidPayload[2] = proposed.roll.d.toByte()
                pidPayload[3] = proposed.pitch.p.toByte()
                pidPayload[4] = proposed.pitch.i.toByte()
                pidPayload[5] = proposed.pitch.d.toByte()
                val liveYaw = AxisPid(
                    p = pidPayload[6].toInt() and 0xFF,
                    i = pidPayload[7].toInt() and 0xFF,
                    d = pidPayload[8].toInt() and 0xFF
                )

                val setReply = exchangeMspLocked(false, AeroTuneNative.MSP_SET_PID, pidPayload, 500)
                if (!setReply.ok) {
                    logger.log("MSP", "MSP_SET_PID 失敗。")
                    return@withLock null
                }

                val eepromReply = exchangeMspLocked(false, AeroTuneNative.MSP_EEPROM_WRITE, null, 1000)
                logger.log(
                    "MSP",
                    "MSP 寫入 PID 至 Prof #${proposed.activePidProfile + 1}: setOk=${setReply.ok} eepromOk=${eepromReply.ok} " +
                        "R=${proposed.roll.p}/${proposed.roll.i}/${proposed.roll.d} " +
                        "P=${proposed.pitch.p}/${proposed.pitch.i}/${proposed.pitch.d}"
                )

                queryFcStatusLocked(proposed.copy(yaw = liveYaw)) ?: proposed.copy(connected = true, yaw = liveYaw)
            }
        }

    // =========================================================================
    // Atomic Betaflight USB CLI Prescription Transaction
    // (# -> profile N -> set ... [verified] -> simplified_tuning apply -> save)
    // =========================================================================

    suspend fun applyCliPrescriptionAtomically(
        baseFc: FlightControllerInfo,
        items: List<PrescriptionChangeItem>,
        needsSliderApply: Boolean
    ): CliApplyOutcome = withContext(Dispatchers.IO) {
        ioMutex.withLock {
            if (ensureConnectedLocked() !is ConnectOutcome.Connected) {
                return@withLock CliApplyOutcome.ConnectionFailed
            }

            // Confirm active profile via MSP before entering CLI
            val syncedFc = queryFcStatusLocked(baseFc) ?: baseFc
            val targetProfileIdx = syncedFc.activePidProfile.coerceIn(0, 3)
            val port = activePort ?: return@withLock CliApplyOutcome.ConnectionFailed

            drainInputLocked(port)

            // 1. Enter Betaflight CLI mode
            var cliEntered = false
            for (attempt in 0 until 2) {
                val enterOut = sendCliLineAndWaitPromptLocked(port, "#", 1400L)
                if (enterOut != null && (enterOut.contains("CLI") || enterOut.trimEnd().endsWith("#"))) {
                    cliEntered = true
                    break
                }
            }
            if (!cliEntered) {
                logger.log("CLI", "無法進入飛控 CLI 模式（請確認飛機處於未解鎖 Disarmed 狀態）。")
                return@withLock CliApplyOutcome.AbortedRollback("無法進入飛控 CLI 模式")
            }

            // 2. Verify active PID profile using READ-ONLY "profile" query (ZERO buzzer beep!).
            // Only send "profile N" if FC is actually on a different profile, and wait for beep to finish.
            val checkProfResp = sendCliLineAndWaitPromptLocked(port, "profile", 1000L)
            val alreadyOnTarget = checkProfResp != null &&
                checkProfResp.contains("profile $targetProfileIdx", ignoreCase = true)
            var switchedProfile = false
            if (!alreadyOnTarget) {
                val profResp = sendCliLineAndWaitPromptLocked(port, "profile $targetProfileIdx", 1000L)
                if (profResp == null || hasCliError(profResp)) {
                    abortCliWithoutSaveLocked(port)
                    return@withLock CliApplyOutcome.AbortedRollback("切換 profile $targetProfileIdx 失敗")
                }
                switchedProfile = true
            }

            // 3. Apply and validate every single parameter line
            for (item in items) {
                val cmd = "set ${item.parameter} = ${item.suggestedValue}"
                val resp = sendCliLineAndWaitPromptLocked(port, cmd, 1200L)
                logger.log("CLI", "TX: $cmd -> RX: ${resp?.replace('\r', ' ')?.replace('\n', ' ')?.trim()}")
                if (resp == null || hasCliError(resp) || !resp.contains("set to", ignoreCase = true)) {
                    logger.log("CLI", "參數驗證未通過 ($cmd)，執行 exit 原子回滾（不寫入 EEPROM）！")
                    abortCliWithoutSaveLocked(port)
                    return@withLock CliApplyOutcome.AbortedRollback("飛控拒絕參數 ${item.parameter} = ${item.suggestedValue}")
                }
            }

            // 4. Synchronize Simplified Tuning Sliders if needed
            if (needsSliderApply) {
                val applyResp = sendCliLineAndWaitPromptLocked(port, "simplified_tuning apply", 1200L)
                logger.log("CLI", "TX: simplified_tuning apply -> RX: ${applyResp?.trim()}")
                if (applyResp == null || hasCliError(applyResp)) {
                    abortCliWithoutSaveLocked(port)
                    return@withLock CliApplyOutcome.AbortedRollback("simplified_tuning apply 執行失敗")
                }
            }

            // If we did switch profile, wait briefly so beeperConfirmationBeeps turns buzzer GPIO OFF
            // before writeEEPROM() freezes Flash/interrupts on STM32F405/F722.
            if (switchedProfile) {
                delay(450)
            }

            // 5. Commit atomically with save AND keep draining USB Bulk IN while F405/F722 erases
            // 128KB Flash sector (~1-2s) and flushes "Saving / Rebooting" until systemReset()!
            return@withLock try {
                val saveBytes = "save\r\n".toByteArray(Charsets.US_ASCII)
                port.write(saveBytes, 1000)
                logger.log("CLI", "已送出 save，等待飛控寫入 EEPROM 並完成重啟（最長 4.5s）...")

                val drainSb = StringBuilder()
                val drainBuf = ByteArray(512)
                val saveDeadline = SystemClock.elapsedRealtime() + 4500L
                while (SystemClock.elapsedRealtime() < saveDeadline) {
                    val n = try {
                        port.read(drainBuf, 150)
                    } catch (_: IOException) {
                        // Expected: FC executed systemReset() and disconnected USB VCP cleanly!
                        logger.log("CLI", "飛控已完成 systemReset() 重啟並斷開舊 VCP 連線。")
                        break
                    } catch (_: Exception) {
                        break
                    }
                    if (n > 0) {
                        drainSb.append(String(drainBuf, 0, n, Charsets.US_ASCII))
                        if (drainSb.toString().contains("Rebooting", ignoreCase = true)) {
                            // Keep draining briefly so FC completes USB TX flush and invokes systemReset()
                            delay(250)
                            break
                        }
                    }
                }

                logger.log(
                    "CLI",
                    "CLI 寫入完成：共套用 ${items.size} 項參數至 Profile #${targetProfileIdx + 1} " +
                        "(RX: ${drainSb.toString().replace('\r', ' ').replace('\n', ' ').trim()})"
                )
                closePortInternal()
                CliApplyOutcome.Success(
                    appliedCount = items.size,
                    profileNumber = targetProfileIdx + 1
                )
            } catch (e: Exception) {
                closePortInternal()
                CliApplyOutcome.Success(
                    appliedCount = items.size,
                    profileNumber = targetProfileIdx + 1
                )
            }
        }
    }

    private fun sendCliLineAndWaitPromptLocked(
        port: UsbSerialPort,
        line: String,
        timeoutMs: Long
    ): String? {
        val tx = "$line\r\n".toByteArray(Charsets.US_ASCII)
        try {
            port.write(tx, 600)
        } catch (e: Exception) {
            logger.log("CLI", "CLI write error ($line): ${e.message}")
            closePortInternal()
            return null
        }

        val sb = StringBuilder()
        val buf = ByteArray(1024)
        val deadline = SystemClock.elapsedRealtime() + timeoutMs
        while (SystemClock.elapsedRealtime() < deadline) {
            val n = try {
                port.read(buf, 80)
            } catch (_: Exception) {
                return null
            }
            if (n > 0) {
                sb.append(String(buf, 0, n, Charsets.US_ASCII))
                val cur = sb.toString()
                if (cur.endsWith("# ") || cur.endsWith("\n#") || cur.endsWith("\r#")) {
                    return cur
                }
            }
        }
        return sb.toString().takeIf { it.isNotEmpty() }
    }

    private suspend fun abortCliWithoutSaveLocked(port: UsbSerialPort) {
        try {
            port.write("exit\r\n".toByteArray(Charsets.US_ASCII), 500)
            delay(300)
        } catch (_: Exception) {
        }
        closePortInternal()
    }

    private fun hasCliError(resp: String): Boolean {
        return resp.contains("###ERROR###", ignoreCase = true) ||
            resp.contains("Invalid name", ignoreCase = true) ||
            resp.contains("Invalid value", ignoreCase = true) ||
            resp.contains("Unknown command", ignoreCase = true)
    }

    private fun extractUsbDevice(intent: Intent): UsbDevice? {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            intent.getParcelableExtra(UsbManager.EXTRA_DEVICE, UsbDevice::class.java)
        } else {
            @Suppress("DEPRECATION")
            intent.getParcelableExtra(UsbManager.EXTRA_DEVICE)
        }
    }

    private fun putInt32LE(buf: ByteArray, offset: Int, value: Int) {
        buf[offset] = (value and 0xFF).toByte()
        buf[offset + 1] = ((value ushr 8) and 0xFF).toByte()
        buf[offset + 2] = ((value ushr 16) and 0xFF).toByte()
        buf[offset + 3] = ((value ushr 24) and 0xFF).toByte()
    }

    private fun putInt16LE(buf: ByteArray, offset: Int, value: Int) {
        buf[offset] = (value and 0xFF).toByte()
        buf[offset + 1] = ((value ushr 8) and 0xFF).toByte()
    }

    private fun getUInt32LE(buf: ByteArray, offset: Int): Long {
        return ((buf[offset].toLong() and 0xFFL)) or
            ((buf[offset + 1].toLong() and 0xFFL) shl 8) or
            ((buf[offset + 2].toLong() and 0xFFL) shl 16) or
            ((buf[offset + 3].toLong() and 0xFFL) shl 24)
    }

    companion object {
        private const val ACTION_USB_PERMISSION = "com.aerotune.pocket.USB_PERMISSION"
        private const val MAX_MSP_RX_PAYLOAD = 4200
    }
}
