package com.flyos.companion.net

import android.content.Context
import android.net.Uri
import android.util.Log
import com.flyos.companion.data.CompanionStore
import java.io.BufferedReader
import java.io.InputStreamReader
import java.io.OutputStream
import java.net.ServerSocket
import java.net.Socket
import java.security.MessageDigest
import java.util.concurrent.Executors

/**
 * Embedded LAN HTTP media server running on Android port 8766.
 * Serves:
 *   GET /media/images/<id>/rgb565?size=466&token=... -> raw 466x466 LE RGB565 bytes
 *   GET /media/audio/<id>/pcm?token=...              -> live-decoded 16kHz mono 16-bit PCM stream
 */
class PhoneMediaServer(private val context: Context, val port: Int = 8766) {

    @Volatile
    private var running = false
    private var serverSocket: ServerSocket? = null
    private val pool = Executors.newCachedThreadPool()

    fun start() {
        if (running) return
        running = true
        pool.execute {
            runCatching {
                val ss = ServerSocket(port)
                serverSocket = ss
                while (running) {
                    val client = ss.accept()
                    pool.execute { handleClient(client) }
                }
            }
        }
    }

    fun stop() {
        running = false
        runCatching { serverSocket?.close() }
        serverSocket = null
        pool.shutdownNow()
    }

    private fun handleClient(socket: Socket) {
        try {
            // Strictly accept only direct local-network peers (never public internet callers).
            if (!WatchApiClient.isPrivateLanAddress(socket.inetAddress)) {
                Log.w("FlyWatch", "blocked non-LAN peer: ${socket.inetAddress}")
                return
            }
            socket.soTimeout = 10_000
            val reader = BufferedReader(InputStreamReader(socket.getInputStream(), Charsets.UTF_8))
            val reqLine = reader.readLine() ?: return
            var headerToken = ""
            while (true) {
                val line = reader.readLine() ?: break
                if (line.isEmpty()) break
                if (line.startsWith("X-M5SW-Token:", ignoreCase = true)) {
                    headerToken = line.substringAfter(':').trim()
                }
            }

            val parts = reqLine.split(" ")
            if (parts.size < 2) return
            val uri = Uri.parse("http://localhost${parts[1]}")
            val path = uri.path ?: return
            val token = headerToken.ifBlank { uri.getQueryParameter("token").orEmpty() }
            val expected = CompanionStore.pairing.value.authToken
            // Fail closed: refuse serving private photos/audio when unpaired or token mismatches (constant-time compare).
            val tokenOk = expected.isNotBlank() && token.isNotBlank() &&
                MessageDigest.isEqual(
                    token.toByteArray(Charsets.UTF_8),
                    expected.toByteArray(Charsets.UTF_8),
                )
            if (!tokenOk) {
                Log.w("FlyWatch", "media auth denied path=$path")
                sendSimple(socket.getOutputStream(), 401, "Unauthorized")
                return
            }

            val out = socket.getOutputStream()
            when {
                path.startsWith("/media/images/") && path.endsWith("/rgb565") -> {
                    val id = path.removePrefix("/media/images/").substringBefore('/').toLongOrNull()
                    val size = uri.getQueryParameter("size")?.toIntOrNull()?.coerceIn(64, 466) ?: 466
                    if (id == null) { sendSimple(out, 400, "Bad ID"); return }
                    Log.i("FlyWatch", "serving image id=$id size=$size")
                    val bytes = PhoneMediaRepository.encodeImageToRgb565(context, id, size)
                    if (bytes == null) { sendSimple(out, 404, "Not Found"); return }
                    val header = "HTTP/1.0 200 OK\r\n" +
                        "Content-Type: application/octet-stream\r\n" +
                        "Content-Length: ${bytes.size}\r\n" +
                        "Connection: close\r\n\r\n"
                    out.write(header.toByteArray(Charsets.US_ASCII))
                    out.write(bytes)
                    out.flush()
                }

                path.startsWith("/media/audio/") && path.endsWith("/pcm") -> {
                    val id = path.removePrefix("/media/audio/").substringBefore('/').toLongOrNull()
                    if (id == null) { sendSimple(out, 400, "Bad ID"); return }
                    Log.i("FlyWatch", "streaming audio pcm id=$id")
                    val header = "HTTP/1.0 200 OK\r\n" +
                        "Content-Type: application/octet-stream\r\n" +
                        "X-Sample-Rate: 16000\r\n" +
                        "Connection: close\r\n\r\n"
                    out.write(header.toByteArray(Charsets.US_ASCII))
                    out.flush()
                    PhoneMediaRepository.streamAudioAsPcm16kMono(context, id, out) {
                        running && !socket.isClosed
                    }
                }

                else -> sendSimple(out, 404, "Not Found")
            }
        } catch (_: Exception) {
        } finally {
            runCatching { socket.close() }
        }
    }

    private fun sendSimple(out: OutputStream, code: Int, msg: String) {
        val body = msg.toByteArray(Charsets.UTF_8)
        val hdr = "HTTP/1.0 $code $msg\r\nContent-Length: ${body.size}\r\nConnection: close\r\n\r\n"
        out.write(hdr.toByteArray(Charsets.US_ASCII))
        out.write(body)
        out.flush()
    }
}
