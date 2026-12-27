package com.aerotune.pocket.data

import android.content.ContentValues
import android.content.Context
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.provider.MediaStore
import android.provider.OpenableColumns
import androidx.core.content.FileProvider
import com.aerotune.pocket.model.SavedBblEntry
import java.io.BufferedOutputStream
import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.io.InputStream
import java.util.Locale

class BblStorageRepository(
    private val context: Context,
    private val logger: DiagnosticLogger
) {
    private val internalBblDir: File
        get() = File(context.filesDir, "bbl").apply { if (!exists()) mkdirs() }

    private val internalReportsDir: File
        get() = File(context.filesDir, "reports").apply { if (!exists()) mkdirs() }

    fun allocateNextFileName(rawCraftName: String): String {
        val prefix = rawCraftName.trim().ifEmpty { "BBL" }
        val prefixLower = "${prefix.lowercase(Locale.US)}_"
        var maxSeq = 0

        fun considerName(name: String) {
            val lower = name.lowercase(Locale.US)
            if (lower.startsWith(prefixLower) && lower.endsWith(".bbl")) {
                val numPart = lower.substring(prefixLower.length, lower.length - 4)
                val seq = numPart.toIntOrNull()
                if (seq != null && seq > maxSeq) {
                    maxSeq = seq
                }
            }
        }

        internalBblDir.listFiles()?.forEach { f ->
            if (f.isFile) considerName(f.name)
        }

        queryDownloadsExistingNames().forEach { considerName(it) }

        var nextSeq = if (maxSeq < 9999) maxSeq + 1 else 9999
        var candidate = String.format(Locale.US, "%s_%04d.BBL", prefix, nextSeq)
        while (File(internalBblDir, candidate).exists() && nextSeq < 9999) {
            nextSeq++
            candidate = String.format(Locale.US, "%s_%04d.BBL", prefix, nextSeq)
        }
        return candidate
    }

    private fun queryDownloadsExistingNames(): List<String> {
        val names = mutableListOf<String>()
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                val projection = arrayOf(MediaStore.Downloads.DISPLAY_NAME)
                val selection = "${MediaStore.Downloads.RELATIVE_PATH} LIKE ?"
                val selectionArgs = arrayOf("%$PUBLIC_SUBFOLDER%")
                context.contentResolver.query(
                    MediaStore.Downloads.EXTERNAL_CONTENT_URI,
                    projection,
                    selection,
                    selectionArgs,
                    null
                )?.use { cursor ->
                    val idx = cursor.getColumnIndex(MediaStore.Downloads.DISPLAY_NAME)
                    while (cursor.moveToNext()) {
                        if (idx >= 0) {
                            cursor.getString(idx)?.let { names.add(it) }
                        }
                    }
                }
            } else {
                @Suppress("DEPRECATION")
                val pubDir = File(
                    Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS),
                    PUBLIC_SUBFOLDER
                )
                pubDir.listFiles()?.forEach { f ->
                    if (f.isFile) names.add(f.name)
                }
            }
        } catch (e: Exception) {
            logger.log("STORAGE", "Query Downloads sequence warning: ${e.message}")
        }
        return names
    }

    inner class BblSessionWriter(val fileName: String) {
        private val tempFile = File(internalBblDir, "$fileName.tmp")
        private val finalFile = File(internalBblDir, fileName)
        private val outStream = BufferedOutputStream(FileOutputStream(tempFile), 65536)
        private var bytesWritten = 0L
        private var closed = false

        fun writeChunk(data: ByteArray, offset: Int, length: Int) {
            if (closed || length <= 0) return
            outStream.write(data, offset, length)
            bytesWritten += length
        }

        fun finishAndExport(): File? {
            if (closed) return if (finalFile.exists()) finalFile else null
            closed = true
            try {
                outStream.flush()
                outStream.close()
            } catch (_: Exception) {
            }

            if (bytesWritten <= 0L) {
                tempFile.delete()
                return null
            }

            if (finalFile.exists()) finalFile.delete()
            val renamed = tempFile.renameTo(finalFile)
            val savedFile = if (renamed) finalFile else tempFile

            exportFileToPublicDownloads(savedFile, fileName, "application/octet-stream")
            return savedFile
        }

        fun abort() {
            if (closed) return
            closed = true
            try {
                outStream.close()
            } catch (_: Exception) {
            }
            tempFile.delete()
        }
    }

    fun createSessionWriter(fileName: String): BblSessionWriter {
        return BblSessionWriter(fileName)
    }

    fun prepareHtmlReportFile(displayBblName: String, logIndex: Int): File {
        val base = displayBblName
            .substringBeforeLast('.')
            .replace(Regex("[^A-Za-z0-9_\\-]"), "_")
            .ifEmpty { "Blackbox" }
        val suffix = if (logIndex > 1) "_Log${logIndex}_AeroScope.html" else "_AeroScope.html"
        return File(internalReportsDir, "$base$suffix")
    }

    fun exportHtmlReportToPublicDownloads(htmlFile: File) {
        if (!htmlFile.exists() || htmlFile.length() <= 0L) return
        // Delete older copy with same name on MediaStore before inserting updated one
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            try {
                val sel = "${MediaStore.Downloads.DISPLAY_NAME} = ? AND ${MediaStore.Downloads.RELATIVE_PATH} LIKE ?"
                context.contentResolver.delete(
                    MediaStore.Downloads.EXTERNAL_CONTENT_URI,
                    sel,
                    arrayOf(htmlFile.name, "%$PUBLIC_SUBFOLDER%")
                )
            } catch (_: Exception) {
            }
        }
        exportFileToPublicDownloads(htmlFile, htmlFile.name, "text/html")
    }

    fun prepareExternalTempBblFile(): File {
        return File(context.cacheDir, "active_external_session.bbl")
    }

    private fun exportFileToPublicDownloads(sourceFile: File, displayName: String, mimeType: String) {
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                val resolver = context.contentResolver
                val values = ContentValues().apply {
                    put(MediaStore.Downloads.DISPLAY_NAME, displayName)
                    put(MediaStore.Downloads.MIME_TYPE, mimeType)
                    put(
                        MediaStore.Downloads.RELATIVE_PATH,
                        "${Environment.DIRECTORY_DOWNLOADS}/$PUBLIC_SUBFOLDER"
                    )
                    put(MediaStore.Downloads.IS_PENDING, 1)
                }
                val itemUri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values)
                if (itemUri != null) {
                    resolver.openOutputStream(itemUri)?.use { dst ->
                        FileInputStream(sourceFile).use { src ->
                            src.copyTo(dst, bufferSize = 65536)
                        }
                    }
                    val doneValues = ContentValues().apply {
                        put(MediaStore.Downloads.IS_PENDING, 0)
                    }
                    resolver.update(itemUri, doneValues, null, null)
                    logger.log("STORAGE", "Exported to Downloads/$PUBLIC_SUBFOLDER/$displayName")
                }
            } else {
                @Suppress("DEPRECATION")
                val pubDir = File(
                    Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS),
                    PUBLIC_SUBFOLDER
                )
                if (!pubDir.exists()) pubDir.mkdirs()
                val dstFile = File(pubDir, displayName)
                sourceFile.copyTo(dstFile, overwrite = true)
                logger.log("STORAGE", "Exported to ${dstFile.absolutePath}")
            }
        } catch (e: Exception) {
            logger.log("STORAGE", "Public Downloads export warning (internal copy is intact): ${e.message}")
        }
    }

    fun listSavedBackups(): List<SavedBblEntry> {
        val files = internalBblDir.listFiles() ?: return emptyList()
        return files
            .filter { it.isFile && it.name.lowercase(Locale.US).endsWith(".bbl") && it.length() > 64L }
            .sortedWith(
                compareByDescending<File> { it.lastModified() }
                    .thenByDescending { it.name }
            )
            .map { f ->
                SavedBblEntry(
                    fileName = f.name,
                    internalFile = f,
                    sizeBytes = f.length(),
                    lastModifiedMillis = f.lastModified()
                )
            }
    }

    fun deleteBackup(entry: SavedBblEntry): Boolean {
        val deletedInternal = entry.internalFile.delete()
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                val selection =
                    "${MediaStore.Downloads.DISPLAY_NAME} = ? AND ${MediaStore.Downloads.RELATIVE_PATH} LIKE ?"
                val args = arrayOf(entry.fileName, "%$PUBLIC_SUBFOLDER%")
                context.contentResolver.delete(
                    MediaStore.Downloads.EXTERNAL_CONTENT_URI,
                    selection,
                    args
                )
            }
        } catch (_: Exception) {
        }
        return deletedInternal
    }

    fun getShareUri(entry: SavedBblEntry): Uri {
        return getFileShareUri(entry.internalFile)
    }

    fun getFileShareUri(file: File): Uri {
        return FileProvider.getUriForFile(
            context,
            "${context.packageName}.fileprovider",
            file
        )
    }

    fun openUriInputStream(uri: Uri): Pair<String, Pair<Long, InputStream>>? {
        val resolver = context.contentResolver
        var displayName = "External.BBL"
        var size = 0L
        resolver.query(uri, null, null, null, null)?.use { cursor ->
            if (cursor.moveToFirst()) {
                val nameIdx = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                val sizeIdx = cursor.getColumnIndex(OpenableColumns.SIZE)
                if (nameIdx >= 0 && !cursor.isNull(nameIdx)) {
                    displayName = cursor.getString(nameIdx)
                }
                if (sizeIdx >= 0 && !cursor.isNull(sizeIdx)) {
                    size = cursor.getLong(sizeIdx)
                }
            }
        }
        val stream = resolver.openInputStream(uri) ?: return null
        return displayName to (size to stream)
    }

    companion object {
        const val PUBLIC_SUBFOLDER = "PocketAeroTune"
    }
}
