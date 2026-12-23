package com.flyos.companion.net

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Typeface
import android.util.Base64
import com.flyos.companion.data.MissingGlyph
import org.json.JSONArray
import org.json.JSONObject
import kotlin.math.ceil
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.roundToInt

/**
 * Renders arbitrary Unicode codepoints (Chinese, Japanese, Korean, symbols) using Android's
 * native Noto Sans CJK / system font into compact 4bpp packed bitmaps matching the M5SW watch's
 * font_glyph.hpp format!
 */
object GlyphRenderer {

    private val uploadedCache = mutableSetOf<Long>()

    fun clearCache() {
        synchronized(uploadedCache) { uploadedCache.clear() }
    }

    fun buildPayload(missing: List<MissingGlyph>, fontSizes: List<Int>): JSONObject? {
        val sizes = if (fontSizes.size >= 3) fontSizes else listOf(15, 20, 28)
        val arr = JSONArray()
        for (m in missing) {
            if (m.sizeIdx !in 0..2) continue
            val key = (m.sizeIdx.toLong() shl 32) or (m.codePoint.toLong() and 0xFFFFFFFFL)
            val already = synchronized(uploadedCache) { key in uploadedCache }
            if (already) continue
            val item = renderOne(m.sizeIdx, m.codePoint, sizes[m.sizeIdx]) ?: continue
            arr.put(item)
            synchronized(uploadedCache) { uploadedCache.add(key) }
            if (arr.length() >= 18) break // keep HTTP POST payload small and fast
        }
        if (arr.length() == 0) return null
        return JSONObject().put("glyphs", arr)
    }

    private fun renderOne(sizeIdx: Int, cp: Int, em: Int): JSONObject? {
        val ch = runCatching { String(Character.toChars(cp)) }.getOrNull() ?: return null
        val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.WHITE
            textSize = em.toFloat()
            typeface = if (sizeIdx == 2) {
                Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)
            } else {
                Typeface.create(Typeface.SANS_SERIF, Typeface.NORMAL)
            }
        }
        val fm = paint.fontMetricsInt
        val adv = ceil(paint.measureText(ch)).toInt().coerceIn(1, 120)
        val cw = (adv + em).coerceAtLeast(em * 2)
        val chH = ((fm.descent - fm.ascent) + em / 2).coerceAtLeast(em + 6)
        val baselineY = -fm.ascent + 2
        val originX = em / 3

        val bmp = Bitmap.createBitmap(cw, chH, Bitmap.Config.ARGB_8888)
        val canvas = Canvas(bmp)
        canvas.drawText(ch, originX.toFloat(), baselineY.toFloat(), paint)

        val pixels = IntArray(cw * chH)
        bmp.getPixels(pixels, 0, cw, 0, 0, cw, chH)
        bmp.recycle()

        var minX = cw; var minY = chH; var maxX = -1; var maxY = -1
        for (y in 0 until chH) {
            for (x in 0 until cw) {
                val a = (pixels[y * cw + x] ushr 24) and 0xFF
                if (a > 8) {
                    if (x < minX) minX = x
                    if (x > maxX) maxX = x
                    if (y < minY) minY = y
                    if (y > maxY) maxY = y
                }
            }
        }
        if (maxX < minX || maxY < minY) {
            return JSONObject()
                .put("s", sizeIdx)
                .put("cp", cp)
                .put("w", 0).put("h", 0)
                .put("bx", 0).put("yt", 0)
                .put("adv", adv)
                .put("b64", "")
        }

        val gw = (maxX - minX + 1).coerceAtMost(60)
        val gh = (maxY - minY + 1).coerceAtMost(60)
        val packed = ByteArray((gw * gh + 1) / 2)
        val gamma = if (em <= 20) 0.88 else 0.94
        var idx = 0
        for (y in 0 until gh) {
            for (x in 0 until gw) {
                val rawA = (pixels[(minY + y) * cw + (minX + x)] ushr 24) and 0xFF
                val nib = min(15, ((rawA / 255.0).pow(gamma) * 15.0).roundToInt())
                if (idx % 2 == 0) {
                    packed[idx / 2] = (packed[idx / 2].toInt() or (nib shl 4)).toByte()
                } else {
                    packed[idx / 2] = (packed[idx / 2].toInt() or nib).toByte()
                }
                idx++
            }
        }
        if (packed.size > 1020) return null

        val bx = (minX - originX).coerceIn(-127, 127)
        val yt = (minY - (baselineY + fm.ascent) + 3).coerceIn(-127, 127)
        return JSONObject()
            .put("s", sizeIdx)
            .put("cp", cp)
            .put("w", gw)
            .put("h", gh)
            .put("bx", bx)
            .put("yt", yt)
            .put("adv", adv)
            .put("b64", Base64.encodeToString(packed, Base64.NO_WRAP))
    }
}
