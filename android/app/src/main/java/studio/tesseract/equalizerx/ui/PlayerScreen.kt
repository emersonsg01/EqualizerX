package studio.tesseract.equalizerx.ui

import android.Manifest
import android.content.ComponentName
import android.content.ContentUris
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.provider.MediaStore
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import androidx.media3.common.MediaItem
import androidx.media3.common.MediaMetadata
import androidx.media3.session.MediaController
import androidx.media3.session.SessionToken
import com.google.common.util.concurrent.MoreExecutors
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext
import studio.tesseract.equalizerx.player.PlaybackService

data class Track(val uri: Uri, val title: String, val artist: String, val durationMs: Long)

private fun queryDeviceAudio(context: Context): List<Track> {
    val tracks = mutableListOf<Track>()
    val projection = arrayOf(MediaStore.Audio.Media._ID, MediaStore.Audio.Media.TITLE,
        MediaStore.Audio.Media.ARTIST, MediaStore.Audio.Media.DURATION)
    context.contentResolver.query(MediaStore.Audio.Media.EXTERNAL_CONTENT_URI, projection,
        "${MediaStore.Audio.Media.IS_MUSIC} != 0", null, "${MediaStore.Audio.Media.TITLE} ASC")?.use { c ->
        while (c.moveToNext()) {
            val id = c.getLong(0)
            tracks += Track(ContentUris.withAppendedId(MediaStore.Audio.Media.EXTERNAL_CONTENT_URI, id),
                c.getString(1) ?: "?", c.getString(2)?.takeIf { it != "<unknown>" } ?: "", c.getLong(3))
        }
    }
    return tracks
}

private fun Track.toMediaItem() = MediaItem.Builder()
    .setUri(uri)
    .setMediaMetadata(MediaMetadata.Builder().setTitle(title).setArtist(artist).build())
    .build()

private fun fmt(ms: Long): String {
    if (ms <= 0) return "0:00"
    val s = ms / 1000
    return "%d:%02d".format(s / 60, s % 60)
}

@Composable
fun PlayerScreen() {
    val context = LocalContext.current
    var controller by remember { mutableStateOf<MediaController?>(null) }
    val library = remember { mutableStateListOf<Track>() }
    var hasPermission by remember { mutableStateOf(false) }
    var title by remember { mutableStateOf("Nada tocando") }
    var artist by remember { mutableStateOf("") }
    var playing by remember { mutableStateOf(false) }
    var position by remember { mutableFloatStateOf(0f) }
    var duration by remember { mutableFloatStateOf(0f) }
    var seeking by remember { mutableStateOf(false) }

    val permission = if (Build.VERSION.SDK_INT >= 33) Manifest.permission.READ_MEDIA_AUDIO
                     else Manifest.permission.READ_EXTERNAL_STORAGE
    val askPermission = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { hasPermission = it }
    val openFiles = rememberLauncherForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { uris ->
        val c = controller ?: return@rememberLauncherForActivityResult
        for (uri in uris) {
            runCatching {
                context.contentResolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION)
            }
            val name = uri.lastPathSegment?.substringAfterLast('/') ?: "Arquivo"
            c.addMediaItem(Track(uri, name, "", 0).toMediaItem())
        }
        if (!c.isPlaying) { c.prepare(); c.play() }
    }

    // Connect to the playback service (it keeps playing with the app closed).
    DisposableEffect(Unit) {
        val token = SessionToken(context, ComponentName(context, PlaybackService::class.java))
        val future = MediaController.Builder(context, token).buildAsync()
        future.addListener({ controller = runCatching { future.get() }.getOrNull() }, MoreExecutors.directExecutor())
        onDispose { MediaController.releaseFuture(future) }
    }
    LaunchedEffect(Unit) {
        hasPermission = ContextCompat.checkSelfPermission(context, permission) == PackageManager.PERMISSION_GRANTED
    }
    LaunchedEffect(hasPermission) {
        if (hasPermission) {
            val found = withContext(Dispatchers.IO) { queryDeviceAudio(context) }
            library.clear()
            library.addAll(found)
        }
    }
    LaunchedEffect(controller) {
        while (true) {
            controller?.let { c ->
                val md = c.mediaMetadata
                title = md.title?.toString() ?: if (c.mediaItemCount > 0) "…" else "Nada tocando"
                artist = md.artist?.toString() ?: ""
                playing = c.isPlaying
                if (!seeking) position = c.currentPosition.coerceAtLeast(0).toFloat()
                duration = c.duration.takeIf { it > 0 }?.toFloat() ?: 0f
            }
            delay(300)
        }
    }

    Column(Modifier.fillMaxSize()) {
        Card("Tesseract Player", subtitle = "Com o EQ e os efeitos do Tesseract Equalizer", highlighted = playing) {
            Text(title, color = Eqx.text, fontSize = 20.sp, fontWeight = FontWeight.SemiBold,
                maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 8.dp))
            Text(artist.ifEmpty { " " }, color = Eqx.textMuted, maxLines = 1)
            Slider(
                value = if (duration > 0) position.coerceIn(0f, duration) else 0f,
                valueRange = 0f..(if (duration > 0) duration else 1f),
                onValueChange = { seeking = true; position = it },
                onValueChangeFinished = { controller?.seekTo(position.toLong()); seeking = false },
                colors = SliderDefaults.colors(thumbColor = Eqx.cyan, activeTrackColor = Eqx.cyan,
                    inactiveTrackColor = Eqx.border),
            )
            Row {
                Text(fmt(position.toLong()), color = Eqx.textMuted, fontFamily = FontFamily.Monospace, fontSize = 12.sp)
                Spacer(Modifier.weight(1f))
                Text(fmt(duration.toLong()), color = Eqx.textMuted, fontFamily = FontFamily.Monospace, fontSize = 12.sp)
            }
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.Center,
                verticalAlignment = Alignment.CenterVertically) {
                TextButton(onClick = { controller?.seekToPrevious() }) { Text("⏮", fontSize = 26.sp, color = Eqx.text) }
                Spacer(Modifier.width(12.dp))
                Button(
                    onClick = { controller?.let { if (it.isPlaying) it.pause() else { it.prepare(); it.play() } } },
                    shape = CircleShape, modifier = Modifier.size(68.dp),
                    colors = ButtonDefaults.buttonColors(containerColor = Eqx.cyan, contentColor = Eqx.bg),
                ) { Text(if (playing) "❚❚" else "▶", fontSize = 22.sp) }
                Spacer(Modifier.width(12.dp))
                TextButton(onClick = { controller?.seekToNext() }) { Text("⏭", fontSize = 26.sp, color = Eqx.text) }
            }
        }

        Row(Modifier.padding(horizontal = 16.dp, vertical = 4.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton(onClick = { openFiles.launch(arrayOf("audio/*", "video/*")) }) { Text("Abrir arquivos") }
            if (!hasPermission)
                Button(onClick = { askPermission.launch(permission) }) { Text("Ver minhas músicas") }
        }

        LazyColumn(Modifier.fillMaxSize()) {
            itemsIndexed(library, key = { _, t -> t.uri.toString() }) { index, t ->
                Row(
                    Modifier
                        .fillMaxWidth()
                        .clickable {
                            controller?.let { c ->
                                c.setMediaItems(library.map { it.toMediaItem() }, index, 0)
                                c.prepare()
                                c.play()
                            }
                        }
                        .padding(horizontal = 20.dp, vertical = 10.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Column(Modifier.weight(1f)) {
                        Text(t.title, color = Eqx.text, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        if (t.artist.isNotEmpty()) Text(t.artist, color = Eqx.textMuted, fontSize = 12.sp, maxLines = 1)
                    }
                    Text(fmt(t.durationMs), color = Eqx.textMuted, fontFamily = FontFamily.Monospace, fontSize = 12.sp)
                }
            }
            if (hasPermission && library.isEmpty())
                item { Text("Nenhuma música encontrada no aparelho.", color = Eqx.textMuted, modifier = Modifier.padding(20.dp)) }
        }
    }
}

