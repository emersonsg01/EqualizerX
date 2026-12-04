package studio.tesseract.equalizerx.remote

import android.content.Context
import android.os.Build
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.io.BufferedReader
import java.io.InputStreamReader
import java.io.OutputStreamWriter
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.net.InetSocketAddress
import java.net.Socket
import java.net.SocketTimeoutException

/** A PC found on the network (or typed by hand). */
data class RemotePc(val name: String, val host: String, val port: Int = 47800)

/**
 * Talks to TesseractEqualizerService over the local network (see
 * apps/service/remote_server.hpp): line-based, same commands as eqxctl.
 */
class RemoteClient(private val context: Context) {
    private var socket: Socket? = null
    private var reader: BufferedReader? = null
    private var writer: OutputStreamWriter? = null
    private val lock = Mutex()
    var pc: RemotePc? = null
        private set

    private val prefs get() = context.getSharedPreferences("remote", Context.MODE_PRIVATE)
    private fun tokenKey(pc: RemotePc) = "token:${pc.host}:${pc.port}"

    fun hasToken(pc: RemotePc) = prefs.contains(tokenKey(pc))
    fun lastPc(): RemotePc? {
        val host = prefs.getString("last.host", null) ?: return null
        return RemotePc(prefs.getString("last.name", host)!!, host, prefs.getInt("last.port", 47800))
    }

    /** Broadcasts EQX_DISCOVER and collects answers for ~1.5 s. */
    suspend fun discover(): List<RemotePc> = withContext(Dispatchers.IO) {
        val found = linkedMapOf<String, RemotePc>()
        runCatching {
            DatagramSocket().use { s ->
                s.broadcast = true
                s.soTimeout = 300
                val msg = "EQX_DISCOVER".toByteArray()
                repeat(3) {
                    s.send(DatagramPacket(msg, msg.size, InetAddress.getByName("255.255.255.255"), 47801))
                }
                val buffer = ByteArray(512)
                val until = System.currentTimeMillis() + 1500
                while (System.currentTimeMillis() < until) {
                    val packet = DatagramPacket(buffer, buffer.size)
                    try {
                        s.receive(packet)
                    } catch (_: SocketTimeoutException) {
                        continue
                    }
                    val text = String(packet.data, 0, packet.length)
                    val parts = text.split(" ", limit = 3)
                    if (parts.size >= 2 && parts[0] == "EQX_HERE") {
                        val host = packet.address.hostAddress ?: continue
                        found[host] = RemotePc(parts.getOrElse(2) { host }, host, parts[1].toIntOrNull() ?: 47800)
                    }
                }
            }
        }
        found.values.toList()
    }

    /** Connects and authenticates with the saved token; returns null on success or an error message. */
    suspend fun connect(pcToConnect: RemotePc): String? = withContext(Dispatchers.IO) {
        lock.withLock {
            var target = pcToConnect
            closeLocked()
            try {
                val s = Socket()
                s.connect(InetSocketAddress(target.host, target.port), 4000)
                s.soTimeout = 8000
                socket = s
                reader = BufferedReader(InputStreamReader(s.getInputStream(), Charsets.UTF_8))
                writer = OutputStreamWriter(s.getOutputStream(), Charsets.UTF_8)
                val hello = askLocked("HELLO EqualizerX-Remote 1")
                if (!hello.startsWith("OK")) return@withContext "Resposta inesperada: $hello"
                // Typed by address: use the computer's own name from now on.
                val name = hello.removePrefix("OK").trim()
                if (name.isNotEmpty() && target.name == target.host) target = target.copy(name = name)
                pc = target
                val token = prefs.getString(tokenKey(target), null) ?: return@withContext "PAIR"
                val auth = askLocked("AUTH $token")
                if (!auth.startsWith("OK")) {
                    prefs.edit().remove(tokenKey(target)).apply()
                    return@withContext "PAIR"
                }
                remember(target)
                null
            } catch (e: Exception) {
                closeLocked()
                "Não foi possível conectar a ${target.host}: ${e.message}"
            }
        }
    }

    /** Pairs with the 6-digit code shown on the PC; null on success. */
    suspend fun pair(target: RemotePc, code: String): String? = withContext(Dispatchers.IO) {
        lock.withLock {
            if (socket == null) return@withContext "Sem conexão"
            val name = "${Build.MANUFACTURER} ${Build.MODEL}".trim().replace("\n", " ")
            val reply = try { askLocked("PAIR ${code.filter { it.isDigit() }} $name") } catch (e: Exception) { "ERROR ${e.message}" }
            if (!reply.startsWith("OK ")) return@withContext reply.removePrefix("ERROR ")
            prefs.edit().putString(tokenKey(target), reply.removePrefix("OK ")).apply()
            remember(target)
            null
        }
    }

    private fun remember(target: RemotePc) {
        pc = target
        prefs.edit().putString("last.host", target.host).putString("last.name", target.name)
            .putInt("last.port", target.port).apply()
    }

    /** One request/response. Throws if the connection is gone. */
    suspend fun ask(line: String): String = withContext(Dispatchers.IO) {
        lock.withLock { askLocked(line) }
    }

    suspend fun askJson(line: String): JSONObject? {
        val reply = runCatching { ask(line) }.getOrNull() ?: return null
        if (!reply.startsWith("OK ")) return null
        return runCatching { JSONObject(reply.substring(3)) }.getOrNull()
    }

    private fun askLocked(line: String): String {
        val w = writer ?: throw IllegalStateException("desconectado")
        w.write(line.replace("\n", " ") + "\n")
        w.flush()
        return reader?.readLine() ?: throw IllegalStateException("conexão encerrada")
    }

    val connected get() = socket?.isConnected == true && socket?.isClosed == false

    fun close() {
        runCatching { socket?.close() }
        socket = null
        reader = null
        writer = null
    }

    private fun closeLocked() = close()
}
