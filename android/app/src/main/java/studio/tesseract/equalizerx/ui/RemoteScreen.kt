package studio.tesseract.equalizerx.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.AssistChip
import androidx.compose.material3.AssistChipDefaults
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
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
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.json.JSONObject
import studio.tesseract.equalizerx.remote.RemoteClient
import studio.tesseract.equalizerx.remote.RemotePc

private object RemoteHolder {
    var client: RemoteClient? = null
}

@Composable
fun RemoteScreen() {
    val context = LocalContext.current
    val client = remember { RemoteHolder.client ?: RemoteClient(context.applicationContext).also { RemoteHolder.client = it } }
    val scope = rememberCoroutineScope()
    var pcs by remember { mutableStateOf(listOf<RemotePc>()) }
    var searching by remember { mutableStateOf(false) }
    var manualHost by remember { mutableStateOf("") }
    var message by remember { mutableStateOf("") }
    var connected by remember { mutableStateOf(client.connected) }
    var pairingPc by remember { mutableStateOf<RemotePc?>(null) }
    var code by remember { mutableStateOf("") }

    var route by remember { mutableStateOf<JSONObject?>(null) }
    var player by remember { mutableStateOf<JSONObject?>(null) }
    var presets by remember { mutableStateOf(listOf<String>()) }

    fun connectTo(pc: RemotePc) = scope.launch {
        message = "Conectando a ${pc.name}…"
        when (val result = client.connect(pc)) {
            null -> { connected = true; message = "" }
            "PAIR" -> { pairingPc = client.pc ?: pc; message = "" }
            else -> message = result
        }
    }

    fun send(line: String) = scope.launch {
        val reply = runCatching { client.ask(line) }.getOrElse { connected = false; "ERROR ${it.message}" }
        if (!reply.startsWith("OK")) message = reply.removePrefix("ERROR ")
    }

    LaunchedEffect(Unit) {
        if (!connected) {
            client.lastPc()?.let { if (client.hasToken(it)) connectTo(it) }
            searching = true
            pcs = client.discover()
            searching = false
        }
    }
    LaunchedEffect(connected) {
        if (!connected) return@LaunchedEffect
        client.askJson("PRESET LIST JSON")?.optJSONArray("presets")?.let { a ->
            presets = (0 until a.length()).map { a.getString(it) }
        }
        while (connected) {
            val r = client.askJson("ROUTE STATUS JSON")
            if (r == null && !client.connected) { connected = false; message = "Conexão perdida"; break }
            route = r
            player = client.askJson("PLAYER STATUS JSON")
            delay(1000)
        }
    }

    pairingPc?.let { pc ->
        AlertDialog(
            onDismissRequest = { pairingPc = null },
            title = { Text("Parear com ${pc.name}") },
            text = {
                androidx.compose.foundation.layout.Column {
                    Text("No PC, abra o Tesseract Equalizer > Configurações > Controle remoto, ligue e toque em “Parear um aparelho”. Digite o código mostrado:")
                    OutlinedTextField(value = code, onValueChange = { code = it.filter(Char::isDigit).take(6) },
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.NumberPassword),
                        label = { Text("Código de 6 dígitos") }, singleLine = true,
                        modifier = Modifier.padding(top = 12.dp))
                }
            },
            confirmButton = {
                Button(enabled = code.length == 6, onClick = {
                    scope.launch {
                        val error = client.pair(pc, code)
                        if (error == null) { connected = true; pairingPc = null; code = "" } else message = error
                    }
                }) { Text("Parear") }
            },
            dismissButton = { TextButton(onClick = { pairingPc = null }) { Text("Cancelar") } },
        )
    }

    LazyColumn(Modifier.fillMaxWidth()) {
        item {
            Text(if (connected) "Controle do PC — ${client.pc?.name ?: ""}" else "Controle do PC",
                color = Eqx.text, fontSize = 22.sp, modifier = Modifier.padding(16.dp))
        }
        if (message.isNotEmpty())
            item { Text(message, color = Eqx.danger, modifier = Modifier.padding(horizontal = 16.dp)) }

        if (!connected) {
            item {
                Card("Computadores na rede", subtitle = "O Tesseract Equalizer do PC precisa estar com o controle remoto ligado (Configurações).",
                    trailing = { if (searching) CircularProgressIndicator(color = Eqx.cyan) }) {
                    if (pcs.isEmpty() && !searching) Text("Nenhum encontrado.", color = Eqx.textMuted)
                    for (pc in pcs)
                        Row(Modifier.fillMaxWidth().clickable { connectTo(pc) }.padding(vertical = 12.dp),
                            verticalAlignment = Alignment.CenterVertically) {
                            Text("🖥  ${pc.name}", color = Eqx.text, modifier = Modifier.weight(1f))
                            Text(pc.host, color = Eqx.textMuted, fontSize = 12.sp)
                        }
                    OutlinedButton(onClick = {
                        scope.launch { searching = true; pcs = client.discover(); searching = false }
                    }) { Text("Procurar de novo") }
                }
            }
            item {
                Card("Conectar pelo endereço", subtitle = "O endereço aparece no PC, em Configurações > Controle remoto.") {
                    OutlinedTextField(value = manualHost, onValueChange = { manualHost = it.trim() },
                        label = { Text("Ex.: 192.168.0.10") }, singleLine = true, modifier = Modifier.fillMaxWidth())
                    Button(enabled = manualHost.isNotEmpty(), modifier = Modifier.padding(top = 8.dp),
                        onClick = { connectTo(RemotePc(manualHost, manualHost)) }) { Text("Conectar") }
                }
            }
        } else {
            val r = route
            item {
                Card("Volume geral") {
                    val gain = r?.optDouble("masterGainDb", 0.0)?.toFloat() ?: 0f
                    val mute = r?.optBoolean("masterMute") ?: false
                    ParamSlider("Master", gain, -60f..12f, "dB") { send("SET master gain %.1f".format(java.util.Locale.US, it)) }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        OutlinedButton(onClick = { send("SET master mute ${if (mute) 0 else 1}") }) {
                            Text(if (mute) "Tirar do mudo" else "Mudo")
                        }
                    }
                }
            }
            item {
                val active = r?.optBoolean("active") ?: false
                Card("Rota", subtitle = if (active) "Fonte: ${r?.optString("sourceName")}" else "Nenhuma rota ativa no PC",
                    highlighted = active) {
                    val outputs = r?.optJSONArray("outputs")
                    if (outputs != null) for (i in 0 until outputs.length()) {
                        val o = outputs.getJSONObject(i)
                        val id = o.optString("id")
                        ParamSlider(o.optString("name"), o.optDouble("gainDb", 0.0).toFloat(), -60f..12f, "dB") {
                            send("SET $id output.gain %.1f".format(java.util.Locale.US, it))
                        }
                    }
                    if (presets.isNotEmpty() && outputs != null) {
                        Text("Aplicar preset em todas as saídas:", color = Eqx.textMuted, fontSize = 12.sp,
                            modifier = Modifier.padding(top = 8.dp))
                        Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            for (p in presets) AssistChip(onClick = {
                                for (i in 0 until outputs.length()) send("PRESET APPLY ${outputs.getJSONObject(i).optString("id")} $p")
                            }, label = { Text(p) }, colors = AssistChipDefaults.assistChipColors(labelColor = Eqx.text))
                        }
                    }
                }
            }
            item {
                val p = player
                val queue = p?.optJSONArray("queue")
                val index = p?.optInt("index", -1) ?: -1
                val title = if (queue != null && index in 0 until queue.length()) queue.getJSONObject(index).optString("title") else "Nada tocando"
                val state = p?.optString("state") ?: "stopped"
                Card("Tesseract Player do PC", subtitle = title, highlighted = state == "playing") {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        OutlinedButton(onClick = { send("PLAYER PREV") }) { Text("⏮") }
                        Button(onClick = { send(if (state == "playing") "PLAYER PAUSE" else "PLAYER PLAY") }) {
                            Text(if (state == "playing") "❚❚" else "▶")
                        }
                        OutlinedButton(onClick = { send("PLAYER NEXT") }) { Text("⏭") }
                    }
                }
            }
            item {
                TextButton(onClick = { client.close(); connected = false }, modifier = Modifier.padding(16.dp)) {
                    Text("Desconectar")
                }
            }
        }
    }
}
