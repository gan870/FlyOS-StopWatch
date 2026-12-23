package com.flyos.companion.net

import android.content.ContentUris
import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Matrix
import android.graphics.Rect
import android.media.AudioAttributes
import android.media.MediaCodec
import android.media.MediaExtractor
import android.media.MediaFormat
import android.media.MediaPlayer
import android.net.Uri
import android.os.Build
import android.provider.MediaStore
import android.util.LruCache
import com.flyos.companion.data.CompanionStore
import com.flyos.companion.data.MediaInfo
import com.flyos.companion.data.PhoneAudioTrack
import com.flyos.companion.data.PhoneImageItem
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.OutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.min
import kotlin.math.roundToInt

object PhoneMediaRepository {

    private var player: MediaPlayer? = null
    private var playingTrack: PhoneAudioTrack? = null
    private val thumbCache = LruCache<Long, Bitmap>(64)

    fun scanAudio(context: Context, limit: Int = 200): List<PhoneAudioTrack> {
        val list = mutableListOf<PhoneAudioTrack>()
        val uri = MediaStore.Audio.Media.EXTERNAL_CONTENT_URI
        val proj = arrayOf(
            MediaStore.Audio.Media._ID,
            MediaStore.Audio.Media.TITLE,
            MediaStore.Audio.Media.ARTIST,
            MediaStore.Audio.Media.ALBUM,
            MediaStore.Audio.Media.DURATION,
            MediaStore.Audio.Media.SIZE,
        )
        val sel = "${MediaStore.Audio.Media.SIZE} > 8192"
        val sort = "${MediaStore.Audio.Media.DATE_MODIFIED} DESC"
        runCatching {
            context.contentResolver.query(uri, proj, sel, null, sort)?.use { c ->
                val idCol = c.getColumnIndexOrThrow(MediaStore.Audio.Media._ID)
                val titleCol = c.getColumnIndexOrThrow(MediaStore.Audio.Media.TITLE)
                val artistCol = c.getColumnIndexOrThrow(MediaStore.Audio.Media.ARTIST)
                val albumCol = c.getColumnIndexOrThrow(MediaStore.Audio.Media.ALBUM)
                val durCol = c.getColumnIndexOrThrow(MediaStore.Audio.Media.DURATION)
                val sizeCol = c.getColumnIndexOrThrow(MediaStore.Audio.Media.SIZE)
                while (c.moveToNext() && list.size < limit) {
                    val id = c.getLong(idCol)
                    val title = c.getString(titleCol).orEmpty().ifBlank { "未知音频" }
                    val rawArtist = c.getString(artistCol).orEmpty()
                    val artist = if (rawArtist.isBlank() || rawArtist == "<unknown>") "未知艺术家" else rawArtist
                    val album = c.getString(albumCol).orEmpty()
                    val durSec = (c.getLong(durCol) / 1000L).toInt().coerceAtLeast(0)
                    val size = c.getLong(sizeCol)
                    val itemUri = ContentUris.withAppendedId(uri, id).toString()
                    list.add(PhoneAudioTrack(id, title, artist, album, durSec, size, itemUri))
                }
            }
        }
        return list
    }

    fun scanImages(context: Context, limit: Int = 120): List<PhoneImageItem> {
        val list = mutableListOf<PhoneImageItem>()
        val uri = MediaStore.Images.Media.EXTERNAL_CONTENT_URI
        val proj = arrayOf(
            MediaStore.Images.Media._ID,
            MediaStore.Images.Media.DISPLAY_NAME,
            MediaStore.Images.Media.DATE_MODIFIED,
            MediaStore.Images.Media.WIDTH,
            MediaStore.Images.Media.HEIGHT,
            MediaStore.Images.Media.SIZE,
        )
        val sort = "${MediaStore.Images.Media.DATE_MODIFIED} DESC"
        runCatching {
            context.contentResolver.query(uri, proj, null, null, sort)?.use { c ->
                val idCol = c.getColumnIndexOrThrow(MediaStore.Images.Media._ID)
                val nameCol = c.getColumnIndexOrThrow(MediaStore.Images.Media.DISPLAY_NAME)
                val dateCol = c.getColumnIndexOrThrow(MediaStore.Images.Media.DATE_MODIFIED)
                val wCol = c.getColumnIndexOrThrow(MediaStore.Images.Media.WIDTH)
                val hCol = c.getColumnIndexOrThrow(MediaStore.Images.Media.HEIGHT)
                val sizeCol = c.getColumnIndexOrThrow(MediaStore.Images.Media.SIZE)
                while (c.moveToNext() && list.size < limit) {
                    val id = c.getLong(idCol)
                    val name = c.getString(nameCol).orEmpty().ifBlank { "IMG_$id" }
                    val itemUri = ContentUris.withAppendedId(uri, id).toString()
                    list.add(
                        PhoneImageItem(
                            id = id,
                            name = name,
                            dateSec = c.getLong(dateCol),
                            width = c.getInt(wCol),
                            height = c.getInt(hCol),
                            sizeBytes = c.getLong(sizeCol),
                            contentUri = itemUri,
                        )
                    )
                }
            }
        }
        return list
    }

    suspend fun loadThumbnail(context: Context, image: PhoneImageItem, sizePx: Int = 240): Bitmap? =
        withContext(Dispatchers.IO) {
            thumbCache.get(image.id)?.let { return@withContext it }
            val uri = Uri.parse(image.contentUri)
            val bmp = runCatching {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                    context.contentResolver.loadThumbnail(uri, android.util.Size(sizePx, sizePx), null)
                } else {
                    decodeScaledCenterCrop(context, uri, sizePx)
                }
            }.getOrNull()
            if (bmp != null) thumbCache.put(image.id, bmp)
            bmp
        }

    fun decodeScaledCenterCrop(context: Context, uri: Uri, targetSize: Int): Bitmap? {
        val opts = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        context.contentResolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it, null, opts) }
        val minDim = min(opts.outWidth, opts.outHeight)
        if (minDim <= 0) return null
        var sample = 1
        while (minDim / (sample * 2) >= targetSize) sample *= 2

        val decodeOpts = BitmapFactory.Options().apply {
            inSampleSize = sample
            inPreferredConfig = Bitmap.Config.ARGB_8888
        }
        val raw = context.contentResolver.openInputStream(uri)?.use {
            BitmapFactory.decodeStream(it, null, decodeOpts)
        } ?: return null

        val out = Bitmap.createBitmap(targetSize, targetSize, Bitmap.Config.ARGB_8888)
        val canvas = Canvas(out)
        val side = min(raw.width, raw.height)
        val left = (raw.width - side) / 2
        val top = (raw.height - side) / 2
        canvas.drawBitmap(raw, Rect(left, top, left + side, top + side), Rect(0, 0, targetSize, targetSize), null)
        raw.recycle()
        return out
    }

    /** Encode phone photo into 466x466 native little-endian RGB565 matching M5SW AMOLED display. */
    fun encodeImageToRgb565(context: Context, imageId: Long, size: Int = 466): ByteArray? {
        val uri = ContentUris.withAppendedId(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, imageId)
        val bmp = decodeScaledCenterCrop(context, uri, size) ?: return null
        val pixels = IntArray(size * size)
        bmp.getPixels(pixels, 0, size, 0, 0, size, size)
        bmp.recycle()

        val out = ByteArray(size * size * 2)
        var j = 0
        for (p in pixels) {
            val r = (p ushr 16) and 0xFF
            val g = (p ushr 8) and 0xFF
            val b = p and 0xFF
            val v = ((r and 0xF8) shl 8) or ((g and 0xFC) shl 3) or (b ushr 3)
            out[j++] = (v and 0xFF).toByte()
            out[j++] = ((v ushr 8) and 0xFF).toByte()
        }
        return out
    }

    /**
     * Hardware-decodes ANY phone audio file (MP3/M4A/AAC/FLAC/OGG/WAV) into 16kHz mono 16-bit PCM
     * and streams bytes directly to the watch HTTP socket in real time!
     */
    fun streamAudioAsPcm16kMono(context: Context, trackId: Long, out: OutputStream, isRunning: () -> Boolean) {
        val uri = ContentUris.withAppendedId(MediaStore.Audio.Media.EXTERNAL_CONTENT_URI, trackId)
        val extractor = MediaExtractor()
        var codec: MediaCodec? = null
        try {
            extractor.setDataSource(context, uri, null)
            var trackIndex = -1
            var format: MediaFormat? = null
            for (i in 0 until extractor.trackCount) {
                val f = extractor.getTrackFormat(i)
                val mime = f.getString(MediaFormat.KEY_MIME) ?: continue
                if (mime.startsWith("audio/")) {
                    trackIndex = i
                    format = f
                    break
                }
            }
            if (trackIndex < 0 || format == null) return
            extractor.selectTrack(trackIndex)

            val mime = format.getString(MediaFormat.KEY_MIME) ?: return
            codec = MediaCodec.createDecoderByType(mime)
            codec.configure(format, null, null, 0)
            codec.start()

            var srcRate = format.getInteger(MediaFormat.KEY_SAMPLE_RATE)
            var srcChannels = format.getInteger(MediaFormat.KEY_CHANNEL_COUNT)
            val dstRate = 16000.0
            var step = srcRate.toDouble() / dstRate
            var phase = 0.0

            val info = MediaCodec.BufferInfo()
            var inputEos = false
            var outputEos = false
            val outBuf = ByteArray(4096)
            var outPos = 0

            while (!outputEos && isRunning()) {
                if (!inputEos) {
                    val inIdx = codec.dequeueInputBuffer(10_000)
                    if (inIdx >= 0) {
                        val ib = codec.getInputBuffer(inIdx)!!
                        val sampleSize = extractor.readSampleData(ib, 0)
                        if (sampleSize < 0) {
                            codec.queueInputBuffer(inIdx, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM)
                            inputEos = true
                        } else {
                            codec.queueInputBuffer(inIdx, 0, sampleSize, extractor.sampleTime, 0)
                            extractor.advance()
                        }
                    }
                }

                val outIdx = codec.dequeueOutputBuffer(info, 10_000)
                if (outIdx == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    val nf = codec.outputFormat
                    if (nf.containsKey(MediaFormat.KEY_SAMPLE_RATE)) srcRate = nf.getInteger(MediaFormat.KEY_SAMPLE_RATE)
                    if (nf.containsKey(MediaFormat.KEY_CHANNEL_COUNT)) srcChannels = nf.getInteger(MediaFormat.KEY_CHANNEL_COUNT)
                    step = srcRate.toDouble() / dstRate
                } else if (outIdx >= 0) {
                    val ob = codec.getOutputBuffer(outIdx)
                    if (ob != null && info.size > 0) {
                        ob.position(info.offset)
                        ob.limit(info.offset + info.size)
                        val sb = ob.order(ByteOrder.LITTLE_ENDIAN).asShortBuffer()
                        val totalFrames = sb.remaining() / srcChannels.coerceAtLeast(1)
                        val mono = ShortArray(totalFrames)
                        for (f in 0 until totalFrames) {
                            var sum = 0
                            for (ch in 0 until srcChannels) sum += sb.get(f * srcChannels + ch).toInt()
                            mono[f] = (sum / srcChannels.coerceAtLeast(1)).coerceIn(-32768, 32767).toShort()
                        }
                        while (phase < totalFrames.toDouble()) {
                            val idx0 = phase.toInt()
                            val idx1 = min(idx0 + 1, totalFrames - 1)
                            val frac = phase - idx0
                            val sample = (mono[idx0] * (1.0 - frac) + mono[idx1] * frac).roundToInt()
                                .coerceIn(-32768, 32767)
                            outBuf[outPos++] = (sample and 0xFF).toByte()
                            outBuf[outPos++] = ((sample ushr 8) and 0xFF).toByte()
                            if (outPos >= outBuf.size) {
                                out.write(outBuf, 0, outPos)
                                outPos = 0
                            }
                            phase += step
                        }
                        phase -= totalFrames.toDouble()
                    }
                    codec.releaseOutputBuffer(outIdx, false)
                    if ((info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) outputEos = true
                }
            }
            if (outPos > 0 && isRunning()) {
                out.write(outBuf, 0, outPos)
            }
            out.flush()
        } catch (_: Exception) {
        } finally {
            runCatching { codec?.stop() }
            runCatching { codec?.release() }
            runCatching { extractor.release() }
        }
    }

    // ---- Direct phone playback (speaker / Bluetooth headphones) ----

    fun playOnPhone(context: Context, track: PhoneAudioTrack) {
        runCatching {
            player?.stop()
            player?.release()
            val mp = MediaPlayer().apply {
                setAudioAttributes(
                    AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_MEDIA)
                        .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                        .build()
                )
                setDataSource(context, Uri.parse(track.contentUri))
                setOnCompletionListener {
                    stepPhoneTrack(context, +1)
                }
                prepare()
                start()
            }
            player = mp
            playingTrack = track
            CompanionStore.setActiveAudio(track.id, onWatch = false)
            CompanionStore.updateMedia(MediaInfo(track.title, track.artist, true, 0, track.durationSec))
        }
    }

    fun togglePhonePlayPause(): Boolean {
        val mp = player ?: return false
        val tr = playingTrack ?: return false
        val nowPlaying = if (mp.isPlaying) {
            mp.pause(); false
        } else {
            mp.start(); true
        }
        CompanionStore.updateMedia(
            MediaInfo(tr.title, tr.artist, nowPlaying, mp.currentPosition / 1000, tr.durationSec)
        )
        return nowPlaying
    }

    fun stepPhoneTrack(context: Context, delta: Int) {
        val list = CompanionStore.audioTracks.value
        if (list.isEmpty()) return
        val curIdx = list.indexOfFirst { it.id == playingTrack?.id }.coerceAtLeast(0)
        val nextIdx = ((curIdx + delta) % list.size + list.size) % list.size
        playOnPhone(context, list[nextIdx])
    }

    fun seekPhoneTo(sec: Int) {
        val mp = player ?: return
        mp.seekTo(sec * 1000)
    }

    fun currentPhoneMedia(): MediaInfo? {
        val mp = player ?: return null
        val tr = playingTrack ?: return null
        return MediaInfo(tr.title, tr.artist, mp.isPlaying, mp.currentPosition / 1000, tr.durationSec)
    }

    fun playByIdOnPhone(context: Context, id: Long): Boolean {
        val tr = CompanionStore.audioTracks.value.firstOrNull { it.id == id }
            ?: scanAudio(context).firstOrNull { it.id == id }
            ?: return false
        playOnPhone(context, tr)
        return true
    }

    fun deleteMediaUri(context: Context, uriStr: String): Boolean {
        return runCatching {
            val rows = context.contentResolver.delete(Uri.parse(uriStr), null, null)
            rows > 0
        }.getOrDefault(false)
    }
}
