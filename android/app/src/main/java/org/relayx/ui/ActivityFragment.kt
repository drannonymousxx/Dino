package org.relayx.ui

import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import androidx.core.content.ContextCompat
import androidx.fragment.app.Fragment
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import org.relayx.R
import org.relayx.app.AppEvent
import org.relayx.app.DinoRuntime
import org.relayx.app.PacketInfo
import org.relayx.databinding.FragmentActivityBinding
import org.relayx.databinding.ItemEventBinding

/** Activity: chronological timeline built from the native packet store and the local event log. */
class ActivityFragment : Fragment() {

    private data class Entry(val icon: Int, val tint: Int, val title: String, val sub: String, val timeMs: Long)

    private var _b: FragmentActivityBinding? = null
    private val b get() = _b!!
    private val adapter = EventAdapter()

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, state: Bundle?): View {
        _b = FragmentActivityBinding.inflate(inflater, container, false)
        return b.root
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        b.list.layoutManager = LinearLayoutManager(requireContext())
        b.list.adapter = adapter
        DinoRuntime.packets.observe(viewLifecycleOwner) { render() }
        DinoRuntime.events.observe(viewLifecycleOwner) { render() }
        Ui.fadeIn(b.list)
    }

    override fun onResume() {
        super.onResume()
        DinoRuntime.refreshPackets()
        render()
    }

    private fun render() {
        if (_b == null) return
        val entries = ArrayList<Entry>()
        DinoRuntime.packets.value.orEmpty().forEach { entries.add(packetEntry(it)) }
        DinoRuntime.events.value.orEmpty().filter { it.kind != "sent" }.forEach { entries.add(eventEntry(it)) }
        entries.sortByDescending { it.timeMs }
        adapter.submit(entries)
        b.tvEmpty.visibility = if (entries.isEmpty()) View.VISIBLE else View.GONE
    }

    private fun packetEntry(p: PacketInfo): Entry {
        val sent = DinoRuntime.sentAlert(p.messageId)
        val time = Ui.toMillis(p.receivedAt)
        return when {
            Ui.isHistory(p) -> Entry(
                R.drawable.ic_check, R.color.status_history,
                getString(R.string.activity_alert_delivered), p.messageId.take(12), time
            )
            sent != null || DinoRuntime.isMine(p) -> Entry(
                R.drawable.ic_warning, R.color.dino_red,
                getString(R.string.activity_alert_created, sent?.category ?: ""), sent?.text ?: p.messageId.take(12), time
            )
            else -> Entry(
                R.drawable.ic_warning, R.color.status_received,
                getString(R.string.activity_alert_received), getString(R.string.alert_incoming_from, Ui.shortId(p.originDeviceId)), time
            )
        }
    }

    private fun eventEntry(e: AppEvent): Entry {
        val (icon, tint) = when (e.kind) {
            "mesh" -> R.drawable.ic_bluetooth to R.color.mesh_active
            "gateway" -> R.drawable.ic_cloud_sync to R.color.status_history
            else -> R.drawable.ic_shield to R.color.dino_red
        }
        return Entry(icon, tint, e.text, "", e.timeMs)
    }

    override fun onDestroyView() {
        super.onDestroyView()
        _b = null
    }

    private class EventAdapter : RecyclerView.Adapter<EventAdapter.VH>() {
        private var items: List<Entry> = emptyList()

        class VH(val b: ItemEventBinding) : RecyclerView.ViewHolder(b.root)

        fun submit(list: List<Entry>) {
            items = list
            notifyDataSetChanged()
        }

        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int) =
            VH(ItemEventBinding.inflate(LayoutInflater.from(parent.context), parent, false))

        override fun getItemCount() = items.size

        override fun onBindViewHolder(h: VH, position: Int) {
            val e = items[position]
            val ctx = h.b.root.context
            h.b.imgIcon.setImageResource(e.icon)
            h.b.imgIcon.setBackgroundResource(R.drawable.bg_circle_tint)
            h.b.imgIcon.setColorFilter(ContextCompat.getColor(ctx, e.tint))
            h.b.tvTitle.text = e.title
            val time = Ui.timeAgo(e.timeMs)
            h.b.tvSub.text = if (e.sub.isEmpty()) time else "$time  •  ${e.sub}"
        }
    }
}
