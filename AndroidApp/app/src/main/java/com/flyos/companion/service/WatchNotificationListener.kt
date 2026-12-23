package com.flyos.companion.service

import android.app.Notification
import android.app.RemoteInput
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.media.AudioManager
import android.media.MediaMetadata
import android.media.session.MediaController
import android.media.session.MediaSessionManager
import android.media.session.PlaybackState
import android.os.Bundle
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import android.view.KeyEvent
import com.flyos.companion.data.ChatMessage
import com.flyos.companion.data.CompanionStore
import com.flyos.companion.data.MediaInfo
import java.text.SimpleDateFormat
import java.util.*
import java.util.concurrent.ConcurrentHashMap

class WatchNotificationListener : NotificationListenerService() {

    private data class ReplyAction(
        val action: Notification.Action,
        val remoteInput: RemoteInput,
    )

    companion object {
        @Volatile
        var instance: WatchNotificationListener? = null
            private set

        private val replyActions = ConcurrentHashMap<Long, ReplyAction>()

        fun sendRemoteReply(context: Context, msgId: Long, text: String): Boolean {
            val ra = replyActions[msgId] ?: return false
            return runCatching {
                val intent = Intent()
                val bundle = Bundle().apply {
                    putCharSequence(ra.remoteInput.resultKey, text)
                }
                RemoteInput.addResultsToIntent(arrayOf(ra.remoteInput), intent, bundle)
                ra.action.actionIntent.send(context, 0, intent)
                true
            }.getOrDefault(false)
        }

        fun dispatchMediaCommand(context: Context, cmd: String) {
            val listener = instance
            val controller = listener?.findActiveMediaController()
            if (controller != null) {
                val tc = controller.transportControls
                when (cmd) {
                    "toggle" -> {
                        val playing = controller.playbackState?.state == PlaybackState.STATE_PLAYING
                        if (playing) tc.pause() else tc.play()
                    }
                    "next" -> tc.skipToNext()
                    "prev" -> tc.skipToPrevious()
                }
                return
            }
            // Fallback to hardware media key events
            val am = context.getSystemService(Context.AUDIO_SERVICE) as? AudioManager ?: return
            val key = when (cmd) {
                "next" -> KeyEvent.KEYCODE_MEDIA_NEXT
                "prev" -> KeyEvent.KEYCODE_MEDIA_PREVIOUS
                else -> KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE
            }
            am.dispatchMediaKeyEvent(KeyEvent(KeyEvent.ACTION_DOWN, key))
            am.dispatchMediaKeyEvent(KeyEvent(KeyEvent.ACTION_UP, key))
        }

        fun readCurrentMedia(context: Context): MediaInfo? {
            return instance?.findActiveMediaController()?.let { c ->
                val meta = c.metadata ?: return@let null
                val title = meta.getString(MediaMetadata.METADATA_KEY_TITLE) ?: return@let null
                val artist = meta.getString(MediaMetadata.METADATA_KEY_ARTIST)
                    ?: meta.getString(MediaMetadata.METADATA_KEY_ALBUM)
                    ?: ""
                val dur = (meta.getLong(MediaMetadata.METADATA_KEY_DURATION) / 1000L).toInt().coerceAtLeast(0)
                val pos = ((c.playbackState?.position ?: 0L) / 1000L).toInt().coerceAtLeast(0)
                val playing = c.playbackState?.state == PlaybackState.STATE_PLAYING
                MediaInfo(title, artist, playing, pos, dur)
            }
        }
    }

    override fun onListenerConnected() {
        super.onListenerConnected()
        instance = this
        CompanionStore.init(this)
    }

    override fun onListenerDisconnected() {
        if (instance === this) instance = null
        super.onListenerDisconnected()
    }

    private fun findActiveMediaController(): MediaController? {
        return runCatching {
            val mgr = getSystemService(Context.MEDIA_SESSION_SERVICE) as MediaSessionManager
            val cn = ComponentName(this, WatchNotificationListener::class.java)
            val controllers = mgr.getActiveSessions(cn)
            controllers.firstOrNull { it.playbackState?.state == PlaybackState.STATE_PLAYING }
                ?: controllers.firstOrNull()
        }.getOrNull()
    }

    override fun onNotificationPosted(sbn: StatusBarNotification) {
        CompanionStore.init(this)
        val settings = CompanionStore.settings.value
        if (!settings.syncNotifications) return
        if (sbn.packageName == packageName) return
        if (sbn.isOngoing) return
        if (settings.forwardPackages.isNotEmpty() && sbn.packageName !in settings.forwardPackages) {
            return
        }

        val extras = sbn.notification.extras ?: return
        val sender = extras.getCharSequence(Notification.EXTRA_TITLE)?.toString()?.trim().orEmpty()
        val body = (extras.getCharSequence(Notification.EXTRA_BIG_TEXT)
            ?: extras.getCharSequence(Notification.EXTRA_TEXT))?.toString()?.trim().orEmpty()
        if (sender.isEmpty() && body.isEmpty()) return

        val appName = runCatching {
            val ai = packageManager.getApplicationInfo(sbn.packageName, 0)
            packageManager.getApplicationLabel(ai).toString()
        }.getOrDefault(sbn.packageName.substringAfterLast('.'))

        val replyAction = findReplyAction(sbn.notification)
        val msgId = CompanionStore.nextMessageId()
        if (replyAction != null) {
            replyActions[msgId] = replyAction
            if (replyActions.size > 40) {
                replyActions.keys.minOrNull()?.let { replyActions.remove(it) }
            }
        }

        val timeStr = SimpleDateFormat("HH:mm", Locale.getDefault()).format(Date(sbn.postTime))
        val msg = ChatMessage(
            id = msgId,
            app = appName.take(18),
            sender = sender.ifEmpty { appName }.take(26),
            text = body.take(120),
            time = timeStr,
            fromWatch = false,
            canReply = replyAction != null,
            packageName = sbn.packageName,
        )
        CompanionStore.appendMessage(msg)
        WatchSyncService.enqueueOutgoingMessage(this, msg)
    }

    private fun findReplyAction(notification: Notification): ReplyAction? {
        val actions = notification.actions ?: return null
        for (a in actions) {
            val inputs = a.remoteInputs ?: continue
            val textInput = inputs.firstOrNull { it.allowFreeFormInput } ?: continue
            return ReplyAction(a, textInput)
        }
        return null
    }
}
