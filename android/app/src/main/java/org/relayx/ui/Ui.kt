package org.relayx.ui

import android.os.Handler
import android.os.Looper
import android.view.View
import android.widget.Toast
import androidx.appcompat.app.AlertDialog
import androidx.fragment.app.Fragment
import androidx.lifecycle.DefaultLifecycleObserver
import androidx.lifecycle.LifecycleOwner
import org.relayx.R
import org.relayx.app.AlertCategory
import org.relayx.app.AlertPriority
import org.relayx.app.DinoRuntime
import org.relayx.app.PacketInfo

/** Small shared UI helpers. */
object Ui {

    /** Native timestamps may be seconds or milliseconds; normalise to milliseconds. */
    fun toMillis(t: Long): Long = if (t in 1..99_999_999_999L) t * 1000 else t

    fun timeAgo(timeMs: Long, now: Long = System.currentTimeMillis()): String {
        if (timeMs <= 0) return "—"
        val diff = (now - timeMs).coerceAtLeast(0)
        val min = diff / 60_000
        return when {
            min < 1 -> "just now"
            min < 60 -> "$min min ago"
            min < 60 * 24 -> "${min / 60} h ago"
            else -> "${min / (60 * 24)} d ago"
        }
    }

    fun shortId(id: String): String = if (id.length <= 12) id else id.take(8) + "…" + id.takeLast(4)

    /** Alert is "active" when authored here and not yet delivered to a gateway. */
    fun isActive(p: PacketInfo) = DinoRuntime.isMine(p) && p.state != "DELIVERED"
    fun isReceived(p: PacketInfo) = !DinoRuntime.isMine(p) && p.state != "DELIVERED"
    fun isHistory(p: PacketInfo) = p.state == "DELIVERED"

    fun fadeIn(v: View, delay: Long = 0) {
        v.alpha = 0f
        v.translationY = 16f
        v.animate().alpha(1f).translationY(0f).setStartDelay(delay).setDuration(280).start()
    }

    /**
     * Confirms and sends an SOS through the native core. The result toast only states what
     * actually happened: the alert was signed and stored locally; relaying depends on peers.
     */
    fun confirmSos(fragment: Fragment) {
        val ctx = fragment.requireContext()
        AlertDialog.Builder(ctx)
            .setTitle(R.string.sos_dialog_title)
            .setMessage(R.string.sos_dialog_msg)
            .setPositiveButton(R.string.sos_confirm) { _, _ ->
                DinoRuntime.sendAlert(
                    AlertCategory.SOS, AlertPriority.CRITICAL, ctx.getString(R.string.sos_default_text)
                ) { r ->
                    if (!fragment.isAdded) return@sendAlert
                    val msg = r.fold(
                        onSuccess = { ctx.getString(R.string.sos_created) },
                        onFailure = { ctx.getString(R.string.sos_failed, it.message ?: "") }
                    )
                    Toast.makeText(ctx, msg, Toast.LENGTH_LONG).show()
                }
            }
            .setNegativeButton(R.string.sos_cancel, null)
            .show()
    }
}

/** Runs [action] immediately and then every [intervalMs] while the owner is at least STARTED. */
class Ticker(owner: LifecycleOwner, private val intervalMs: Long, private val action: () -> Unit) :
    DefaultLifecycleObserver {

    private val handler = Handler(Looper.getMainLooper())
    private val loop = object : Runnable {
        override fun run() {
            action()
            handler.postDelayed(this, intervalMs)
        }
    }

    init {
        owner.lifecycle.addObserver(this)
    }

    override fun onStart(owner: LifecycleOwner) {
        handler.post(loop)
    }

    override fun onStop(owner: LifecycleOwner) {
        handler.removeCallbacks(loop)
    }
}
