package com.hcode91.pocketgen.data

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.OpenableColumns
import androidx.documentfile.provider.DocumentFile
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.withContext
import kotlinx.serialization.Serializable
import kotlinx.serialization.encodeToString
import kotlinx.serialization.json.Json
import java.security.MessageDigest

/** What the user pointed PocketGen at for one game. Files stay where they are; only a link is kept. */
@Serializable
data class ImportedFiles(
    val uri: String,
    val isFolder: Boolean,
    val displayName: String,
    val sizeBytes: Long,
    val fileCount: Int = 1,
    val sha1: String? = null,
)

class ImportStore(private val context: Context) {
    private val prefs = context.getSharedPreferences("imports", Context.MODE_PRIVATE)
    private val json = Json { ignoreUnknownKeys = true }

    private val _imports = MutableStateFlow(readAll())
    val imports: StateFlow<Map<String, ImportedFiles>> = _imports.asStateFlow()

    private fun readAll(): Map<String, ImportedFiles> =
        prefs.all.mapNotNull { (key, value) ->
            (value as? String)?.let { runCatching { key to json.decodeFromString<ImportedFiles>(it) }.getOrNull() }
        }.toMap()

    private fun save(gameId: String, files: ImportedFiles) {
        prefs.edit().putString(gameId, json.encodeToString(files)).apply()
        _imports.value = _imports.value + (gameId to files)
    }

    fun remove(gameId: String) {
        _imports.value[gameId]?.let { old ->
            runCatching {
                context.contentResolver.releasePersistableUriPermission(
                    Uri.parse(old.uri), Intent.FLAG_GRANT_READ_URI_PERMISSION
                )
            }
        }
        prefs.edit().remove(gameId).apply()
        _imports.value = _imports.value - gameId
    }

    suspend fun importFile(gameId: String, uri: Uri) = withContext(Dispatchers.IO) {
        keepAccess(uri)
        var name = uri.lastPathSegment ?: "file"
        var size = -1L
        context.contentResolver.query(uri, null, null, null, null)?.use { c ->
            if (c.moveToFirst()) {
                c.getColumnIndex(OpenableColumns.DISPLAY_NAME).takeIf { it >= 0 }?.let { name = c.getString(it) }
                c.getColumnIndex(OpenableColumns.SIZE).takeIf { it >= 0 && !c.isNull(it) }?.let { size = c.getLong(it) }
            }
        }
        save(gameId, ImportedFiles(uri.toString(), isFolder = false, displayName = name, sizeBytes = size))
    }

    suspend fun importFolder(gameId: String, treeUri: Uri) = withContext(Dispatchers.IO) {
        keepAccess(treeUri)
        val root = DocumentFile.fromTreeUri(context, treeUri)
        var count = 0
        var total = 0L
        fun walk(dir: DocumentFile) {
            for (f in dir.listFiles()) {
                if (f.isDirectory) walk(f) else { count++; total += f.length() }
            }
        }
        root?.let(::walk)
        save(
            gameId,
            ImportedFiles(
                uri = treeUri.toString(),
                isFolder = true,
                displayName = root?.name ?: "folder",
                sizeBytes = total,
                fileCount = count,
            )
        )
    }

    /**
     * SHA-1 of an imported single file, used later to recognise exactly which
     * release/dump the user has. [onProgress] gets 0f..1f when the size is known.
     */
    suspend fun hash(gameId: String, onProgress: (Float) -> Unit): String? = withContext(Dispatchers.IO) {
        val files = _imports.value[gameId] ?: return@withContext null
        if (files.isFolder) return@withContext null
        val digest = MessageDigest.getInstance("SHA-1")
        val buffer = ByteArray(1 shl 20)
        var read = 0L
        context.contentResolver.openInputStream(Uri.parse(files.uri))?.use { input ->
            while (true) {
                val n = input.read(buffer)
                if (n < 0) break
                digest.update(buffer, 0, n)
                read += n
                if (files.sizeBytes > 0) onProgress((read.toFloat() / files.sizeBytes).coerceIn(0f, 1f))
            }
        } ?: return@withContext null
        val hex = digest.digest().joinToString("") { "%02x".format(it) }
        save(gameId, files.copy(sha1 = hex))
        hex
    }

    private fun keepAccess(uri: Uri) {
        runCatching {
            context.contentResolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
    }
}

fun formatBytes(bytes: Long): String {
    if (bytes < 0) return "unknown size"
    val units = listOf("B", "KB", "MB", "GB", "TB")
    var value = bytes.toDouble()
    var i = 0
    while (value >= 1024 && i < units.lastIndex) { value /= 1024; i++ }
    return if (i == 0) "$bytes B" else "%.1f %s".format(value, units[i])
}
