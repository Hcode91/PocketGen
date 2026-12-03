package com.hcode91.pocketgen.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Search
import androidx.compose.material3.FilterChip
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.hcode91.pocketgen.data.Game
import com.hcode91.pocketgen.data.ImportedFiles
import com.hcode91.pocketgen.data.PortType
import com.hcode91.pocketgen.ports.Ports

enum class Grouping(val label: String) { SYSTEM("By system"), YEAR("By year"), AZ("A–Z") }

@Composable
fun LibraryScreen(
    games: List<Game>,
    imports: Map<String, ImportedFiles>,
    onOpen: (Game) -> Unit,
) {
    var query by rememberSaveable { mutableStateOf("") }
    var portFilter by rememberSaveable { mutableStateOf<String?>(null) }
    var grouping by rememberSaveable { mutableStateOf(Grouping.SYSTEM) }
    var onlyImported by rememberSaveable { mutableStateOf(false) }

    val visible = remember(games, imports, query, portFilter, onlyImported) {
        games.filter { g ->
            (query.isBlank() || g.title.contains(query, ignoreCase = true) ||
                g.system.contains(query, ignoreCase = true)) &&
                (portFilter == null || g.portType.name == portFilter) &&
                (!onlyImported || imports.containsKey(g.id))
        }
    }
    val sections: List<Pair<String, List<Game>>> = remember(visible, grouping) {
        when (grouping) {
            Grouping.SYSTEM -> visible.groupBy { it.system }
                .toList()
                .sortedWith(compareByDescending<Pair<String, List<Game>>> { it.second.size }.thenBy { it.first })
                .map { (k, v) -> k to v.sortedWith(compareBy({ it.year ?: 9999 }, { it.title })) }
            Grouping.YEAR -> visible.groupBy { it.year?.let { y -> "${y / 10 * 10}s" } ?: "Unknown" }
                .toList()
                .sortedBy { it.first }
                .map { (k, v) -> k to v.sortedWith(compareBy({ it.year ?: 9999 }, { it.title })) }
            Grouping.AZ -> listOf("All games" to visible.sortedBy { it.title.lowercase() })
        }
    }

    Column(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background).statusBarsPadding()) {
        Row(Modifier.padding(horizontal = 16.dp, vertical = 12.dp), verticalAlignment = Alignment.CenterVertically) {
            Text("PocketGen", style = MaterialTheme.typography.headlineSmall, fontWeight = FontWeight.Black)
            Spacer(Modifier.weight(1f))
            Text(
                "${imports.size} of ${games.size} ready",
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        OutlinedTextField(
            value = query,
            onValueChange = { query = it },
            modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp),
            placeholder = { Text("Search games or systems") },
            leadingIcon = { Icon(Icons.Filled.Search, contentDescription = null) },
            singleLine = true,
            shape = RoundedCornerShape(14.dp),
        )
        Row(
            Modifier.horizontalScroll(rememberScrollState()).padding(horizontal = 12.dp, vertical = 8.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Grouping.entries.forEach { g ->
                FilterChip(selected = grouping == g, onClick = { grouping = g }, label = { Text(g.label) })
            }
            FilterChip(selected = onlyImported, onClick = { onlyImported = !onlyImported }, label = { Text("Files added") })
        }
        Row(
            Modifier.horizontalScroll(rememberScrollState()).padding(horizontal = 12.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            FilterChip(selected = portFilter == null, onClick = { portFilter = null }, label = { Text("All types") })
            PortType.entries.forEach { p ->
                val count = games.count { it.portType == p }
                FilterChip(
                    selected = portFilter == p.name,
                    onClick = { portFilter = if (portFilter == p.name) null else p.name },
                    label = { Text("${p.label} ($count)") },
                    leadingIcon = { Box(Modifier.size(8.dp).clip(CircleShape).background(p.color())) },
                )
            }
        }

        if (visible.isEmpty()) {
            Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                Text("No games match.", color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            return@Column
        }

        LazyVerticalGrid(
            columns = GridCells.Adaptive(minSize = 112.dp),
            contentPadding = PaddingValues(12.dp),
            horizontalArrangement = Arrangement.spacedBy(10.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp),
            modifier = Modifier.fillMaxSize(),
        ) {
            sections.forEach { (header, list) ->
                item(key = "h_$header", span = { GridItemSpan(maxLineSpan) }) {
                    Row(Modifier.padding(top = 10.dp, bottom = 2.dp), verticalAlignment = Alignment.Bottom) {
                        Text(header, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
                        Spacer(Modifier.size(8.dp))
                        Text(
                            "${list.size}",
                            style = MaterialTheme.typography.labelMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                }
                items(list, key = { "${header}_${it.id}" }) { game ->
                    GameTile(game, imported = imports.containsKey(game.id), onClick = { onOpen(game) })
                }
            }
        }
    }
}

@Composable
fun GameTile(game: Game, imported: Boolean, onClick: () -> Unit) {
    val base = systemColor(game.system)
    Column(
        Modifier
            .clip(RoundedCornerShape(14.dp))
            .background(MaterialTheme.colorScheme.surface)
            .clickable(onClick = onClick)
    ) {
        Box(
            Modifier
                .fillMaxWidth()
                .aspectRatio(0.78f)
                .background(Brush.linearGradient(listOf(base, base.copy(alpha = 0.55f), Color(0xFF1B1720)))),
        ) {
            Text(
                game.monogram,
                modifier = Modifier.align(Alignment.Center),
                fontSize = 34.sp,
                fontWeight = FontWeight.Black,
                color = Color.White.copy(alpha = if (imported) 0.95f else 0.55f),
            )
            Row(
                Modifier
                    .align(Alignment.TopStart)
                    .padding(6.dp)
                    .clip(RoundedCornerShape(50))
                    .background(Color.Black.copy(alpha = 0.45f))
                    .padding(horizontal = 6.dp, vertical = 2.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Box(Modifier.size(7.dp).clip(CircleShape).background(game.portType.color()))
                Spacer(Modifier.size(4.dp))
                Text(game.portType.label, fontSize = 9.sp, color = Color.White, maxLines = 1)
            }
            if (Ports.get(game.id) != null) {
                Text(
                    "Port ready",
                    modifier = Modifier
                        .align(Alignment.BottomStart)
                        .padding(6.dp)
                        .clip(RoundedCornerShape(50))
                        .background(MaterialTheme.colorScheme.primary)
                        .padding(horizontal = 6.dp, vertical = 2.dp),
                    fontSize = 9.sp,
                    color = Color.White,
                )
            }
            Text(
                if (imported) "Files added" else "Files needed",
                modifier = Modifier
                    .align(Alignment.BottomEnd)
                    .padding(6.dp)
                    .clip(RoundedCornerShape(50))
                    .background(if (imported) Color(0xFF2E7D4F) else Color.Black.copy(alpha = 0.45f))
                    .padding(horizontal = 6.dp, vertical = 2.dp),
                fontSize = 9.sp,
                color = Color.White,
            )
        }
        Column(Modifier.padding(horizontal = 8.dp, vertical = 6.dp)) {
            Text(
                game.title,
                style = MaterialTheme.typography.labelLarge,
                maxLines = 2,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.height(36.dp),
            )
            Text(
                listOfNotNull(game.year?.toString(), game.system).joinToString(" · "),
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
        }
    }
}
