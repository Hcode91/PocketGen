package com.hcode91.pocketgen.ui

import android.content.Intent
import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Folder
import androidx.compose.material.icons.filled.InsertDriveFile
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material3.AssistChip
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.hcode91.pocketgen.data.Game
import com.hcode91.pocketgen.data.ImportStore
import com.hcode91.pocketgen.data.ImportedFiles
import com.hcode91.pocketgen.apk.GameApkMaker
import com.hcode91.pocketgen.data.formatBytes
import com.hcode91.pocketgen.ports.PlayerActivity
import com.hcode91.pocketgen.ports.Ports
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun GameScreen(
    game: Game,
    imported: ImportedFiles?,
    store: ImportStore,
    onBack: () -> Unit,
) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var busy by remember { mutableStateOf<String?>(null) }
    var progress by remember { mutableStateOf<Float?>(null) }
    val port = remember(game.id) { Ports.get(game.id) }
    var romCheck by remember { mutableStateOf<Pair<Boolean, String>?>(null) }
    var apkStatus by remember { mutableStateOf<String?>(null) }

    // For games with a port, check the added file against what the port needs.
    LaunchedEffect(imported?.uri) {
        romCheck = null
        val files = imported ?: return@LaunchedEffect
        if (port == null) return@LaunchedEffect
        if (files.isFolder && !port.folders) {
            romCheck = false to "This game needs a single file, not a folder. Use Add file."
            return@LaunchedEffect
        }
        romCheck = withContext(Dispatchers.IO) {
            runCatching { port.check(context, Uri.parse(files.uri)) }
                .getOrElse { false to "Could not read this file: ${it.message}" }
        }
    }

    val pickFile = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) scope.launch {
            busy = "Adding file…"
            store.importFile(game.id, uri)
            busy = null
        }
    }
    val pickFolder = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri ->
        if (uri != null) scope.launch {
            busy = "Reading folder…"
            store.importFolder(game.id, uri)
            busy = null
        }
    }

    Column(
        Modifier
            .fillMaxSize()
            .background(MaterialTheme.colorScheme.background)
            // Swallow taps so tiles on the library underneath can't be hit.
            .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null) {}
            .verticalScroll(rememberScrollState())
            .statusBarsPadding()
            .navigationBarsPadding()
    ) {
        val base = systemColor(game.system)
        Box(
            Modifier
                .fillMaxWidth()
                .height(200.dp)
                .background(Brush.verticalGradient(listOf(base, MaterialTheme.colorScheme.background)))
        ) {
            IconButton(onClick = onBack, modifier = Modifier.padding(4.dp)) {
                Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Back", tint = Color.White)
            }
            Text(
                game.monogram,
                modifier = Modifier.align(Alignment.Center),
                fontSize = 64.sp,
                fontWeight = FontWeight.Black,
                color = Color.White.copy(alpha = 0.8f),
            )
        }

        Column(Modifier.padding(horizontal = 20.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            Text(game.title, style = MaterialTheme.typography.headlineSmall, fontWeight = FontWeight.Bold)
            Text(
                listOfNotNull(
                    game.entry.release.ifBlank { null } ?: game.year?.toString(),
                    game.entry.developer,
                ).joinToString(" · "),
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )

            // Port type
            Column(
                Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(14.dp))
                    .background(MaterialTheme.colorScheme.surface)
                    .padding(14.dp)
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.size(10.dp).clip(CircleShape).background(game.portType.color()))
                    Spacer(Modifier.size(8.dp))
                    Text(game.portType.label, fontWeight = FontWeight.SemiBold)
                }
                Spacer(Modifier.height(6.dp))
                Text(game.portType.blurb, style = MaterialTheme.typography.bodyMedium)
                if (port != null) {
                    Spacer(Modifier.height(6.dp))
                    Text(
                        "Port ready: recompiled to native code on your phone each time it starts. " +
                            "Add ${port.filesHint}.",
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.secondary,
                    )
                }
                Spacer(Modifier.height(6.dp))
                Text(
                    "Source system: ${game.system}",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }

            if (game.entry.platforms.isNotEmpty()) {
                Text("Released on", style = MaterialTheme.typography.titleSmall)
                FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    game.entry.platforms.forEach { AssistChip(onClick = {}, label = { Text(it) }) }
                }
            }

            // Your files
            Text("Your files", style = MaterialTheme.typography.titleSmall)
            if (imported == null) {
                Text(
                    "Point PocketGen at your own copy of the game. A ROM or disc image is a single file; " +
                        "a PC install is a folder. Your files stay where they are.",
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            } else {
                Column(
                    Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(14.dp))
                        .background(MaterialTheme.colorScheme.surface)
                        .padding(14.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    Text(imported.displayName, fontWeight = FontWeight.SemiBold)
                    Text(
                        if (imported.isFolder) "Folder · ${imported.fileCount} files · ${formatBytes(imported.sizeBytes)}"
                        else "File · ${formatBytes(imported.sizeBytes)}",
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    if (imported.sha1 != null) {
                        Text("SHA-1", style = MaterialTheme.typography.labelSmall)
                        Text(imported.sha1, fontFamily = FontFamily.Monospace, fontSize = 12.sp)
                        Text(
                            "Not checked yet: the list of known-good versions comes with each game's port.",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    } else if (!imported.isFolder) {
                        TextButton(
                            enabled = busy == null,
                            onClick = {
                                scope.launch {
                                    busy = "Hashing…"
                                    progress = 0f
                                    store.hash(game.id) { progress = it }
                                    progress = null
                                    busy = null
                                }
                            },
                        ) { Text("Work out file hash") }
                    }
                    romCheck?.let { (ok, msg) ->
                        Text(
                            msg,
                            style = MaterialTheme.typography.bodySmall,
                            color = if (ok) Color(0xFF6FD39A) else MaterialTheme.colorScheme.primary,
                        )
                    }
                    TextButton(enabled = busy == null, onClick = { store.remove(game.id) }) { Text("Remove") }
                }
            }

            busy?.let { msg ->
                Text(msg, style = MaterialTheme.typography.bodySmall)
                val p = progress
                if (p != null) LinearProgressIndicator(progress = { p }, modifier = Modifier.fillMaxWidth())
                else LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
            }

            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                OutlinedButton(enabled = busy == null, onClick = { pickFile.launch(arrayOf("*/*")) }) {
                    Icon(Icons.Filled.InsertDriveFile, contentDescription = null)
                    Spacer(Modifier.size(6.dp))
                    Text(if (imported == null) "Add file" else "Change file")
                }
                OutlinedButton(enabled = busy == null, onClick = { pickFolder.launch(null) }) {
                    Icon(Icons.Filled.Folder, contentDescription = null)
                    Spacer(Modifier.size(6.dp))
                    Text("Add folder")
                }
            }

            val canPlay = port != null && imported != null && (!imported.isFolder || port.folders) && romCheck?.first == true
            Button(
                onClick = { imported?.let { context.startActivity(PlayerActivity.intent(context, game.id, Uri.parse(it.uri))) } },
                enabled = canPlay,
                modifier = Modifier.fillMaxWidth(),
            ) {
                Icon(Icons.Filled.PlayArrow, contentDescription = null)
                Spacer(Modifier.size(6.dp))
                Text(
                    when {
                        port == null -> "Play — port not built yet"
                        imported == null -> "Add your ROM set to play"
                        romCheck == null -> "Checking your files…"
                        canPlay -> "Play"
                        else -> "Your files don't match this game yet"
                    }
                )
            }

            if (canPlay && imported != null) {
                OutlinedButton(
                    enabled = busy == null,
                    modifier = Modifier.fillMaxWidth(),
                    onClick = {
                        if (!GameApkMaker.canInstall(context)) {
                            apkStatus = "Allow PocketGen to install apps, then tap Make APK again."
                            GameApkMaker.openInstallPermissionSettings(context)
                        } else scope.launch {
                            busy = "Building the APK…"
                            val result = withContext(Dispatchers.IO) {
                                runCatching {
                                    // A game APK carries one file: pack a folder into a zip first.
                                    val file = if (imported.isFolder) {
                                        val packed = port?.packFolder ?: error("This game can't be packed from a folder")
                                        Uri.fromFile(packed(context, Uri.parse(imported.uri), java.io.File(context.cacheDir, "${game.id}.zip")))
                                    } else Uri.parse(imported.uri)
                                    GameApkMaker.build(context, game.id, game.title, file)
                                }
                            }
                            busy = null
                            result.onSuccess {
                                apkStatus = "Saved as ${it.apk.name} in PocketGen's apks folder. " +
                                    "It contains your game file, so keep it to your own devices."
                                GameApkMaker.install(context, it.apk)
                            }.onFailure { apkStatus = "Could not build the APK: ${it.message}" }
                        }
                    },
                ) { Text("Make APK") }
                apkStatus?.let {
                    Text(it, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
            }

            game.entry.infoUrl?.let { url ->
                TextButton(onClick = {
                    context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)))
                }) { Text("Game info page") }
            }
            Spacer(Modifier.height(24.dp))
        }
    }
}
