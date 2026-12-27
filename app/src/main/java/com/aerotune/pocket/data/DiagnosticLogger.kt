package com.aerotune.pocket.data

import android.content.Context
import android.net.Uri
import android.util.Log
import androidx.core.content.FileProvider
import com.aerotune.pocket.BuildConfig
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import java.io.File
import java.time.LocalDateTime
import java.time.format.DateTimeFormatter
import java.util.Locale

class DiagnosticLogger {
    private val lock = Any()
    private val buffer = ArrayDeque<String>(MAX_LINES)
    private val _logs = MutableStateFlow<List<String>>(emptyList())
    val logs: StateFlow<List<String>> = _logs.asStateFlow()

    private val timeFormatter = DateTimeFormatter.ofPattern("HH:mm:ss.SSS", Locale.US)
    private val fileFormatter = DateTimeFormatter.ofPattern("yyyyMMdd_HHmmss", Locale.US)

    fun log(tag: String, message: String) {
        val ts = LocalDateTime.now().format(timeFormatter)
        val line = "$ts [$tag] $message"
        Log.i(LOGCAT_TAG, line)
        synchronized(lock) {
            if (buffer.size >= MAX_LINES) {
                buffer.removeFirst()
            }
            buffer.addLast(line)
            _logs.value = buffer.toList()
        }
    }

    fun clear() {
        synchronized(lock) {
            buffer.clear()
            _logs.value = emptyList()
        }
    }

    fun dumpText(): String {
        val snapshot = synchronized(lock) { buffer.toList() }
        return snapshot.joinToString(separator = "\n")
    }

    fun exportToShareUri(context: Context): Uri {
        val stamp = LocalDateTime.now().format(fileFormatter)
        val outFile = File(context.cacheDir, "PocketAeroTune_Diag_$stamp.log")
        val header = "# Pocket AeroTune v${BuildConfig.VERSION_NAME} (${BuildConfig.VERSION_CODE}) Diagnostic Log\n"
        outFile.writeText(header + dumpText(), Charsets.UTF_8)
        return FileProvider.getUriForFile(
            context,
            "${context.packageName}.fileprovider",
            outFile
        )
    }

    companion object {
        private const val LOGCAT_TAG = "PocketAeroTune"
        private const val MAX_LINES = 500
    }
}
