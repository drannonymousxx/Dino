package org.relayx.ui

import android.content.Intent
import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.LinearLayout
import androidx.appcompat.app.AppCompatActivity
import androidx.recyclerview.widget.RecyclerView
import androidx.viewpager2.widget.ViewPager2
import org.relayx.R
import org.relayx.app.DinoRuntime
import org.relayx.databinding.ActivityOnboardingBinding
import org.relayx.databinding.ItemOnboardingBinding

/** Three-slide introduction shown on first launch only. */
class OnboardingActivity : AppCompatActivity() {

    private data class Slide(val image: Int, val title: Int, val desc: Int)

    private val slides = listOf(
        Slide(R.drawable.dino_waving, R.string.slide1_title, R.string.slide1_desc),
        Slide(R.drawable.dino_smartphone, R.string.slide2_title, R.string.slide2_desc),
        Slide(R.drawable.dino_confident, R.string.slide3_title, R.string.slide3_desc)
    )

    private lateinit var binding: ActivityOnboardingBinding

    override fun onCreate(savedInstanceState: Bundle?) {
        setTheme(R.style.Theme_Dino_Onboarding)
        super.onCreate(savedInstanceState)
        binding = ActivityOnboardingBinding.inflate(layoutInflater)
        setContentView(binding.root)

        binding.pager.adapter = SlideAdapter()
        buildDots()
        binding.pager.registerOnPageChangeCallback(object : ViewPager2.OnPageChangeCallback() {
            override fun onPageSelected(position: Int) = showPage(position)
        })
        showPage(0)

        binding.btnNext.setOnClickListener {
            val next = binding.pager.currentItem + 1
            if (next < slides.size) binding.pager.setCurrentItem(next, true) else finishOnboarding()
        }
        binding.btnSkip.setOnClickListener { finishOnboarding() }
    }

    private fun showPage(position: Int) {
        val last = position == slides.lastIndex
        binding.btnNext.setText(if (last) R.string.onboarding_get_started else R.string.onboarding_next)
        binding.btnSkip.visibility = if (last) View.INVISIBLE else View.VISIBLE
        for (i in 0 until binding.dots.childCount) {
            val dot = binding.dots.getChildAt(i)
            val target = resources.getDimensionPixelSize(if (i == position) R.dimen.dot_active_width else R.dimen.dot_size)
            val lp = dot.layoutParams
            android.animation.ValueAnimator.ofInt(lp.width, target).apply {
                duration = 200
                addUpdateListener {
                    lp.width = it.animatedValue as Int
                    dot.layoutParams = lp
                }
                start()
            }
            dot.setBackgroundResource(if (i == position) R.drawable.bg_pill_brand else R.drawable.bg_pill_tint2)
        }
    }

    private fun buildDots() {
        val size = resources.getDimensionPixelSize(R.dimen.dot_size)
        val gap = resources.getDimensionPixelSize(R.dimen.dot_spacing)
        repeat(slides.size) { i ->
            val dot = View(this)
            dot.layoutParams = LinearLayout.LayoutParams(size, size).apply {
                if (i > 0) marginStart = gap
            }
            binding.dots.addView(dot)
        }
    }

    private fun finishOnboarding() {
        DinoRuntime.setOnboardingDone()
        startActivity(Intent(this, SetupActivity::class.java))
        finish()
    }

    private inner class SlideAdapter : RecyclerView.Adapter<SlideAdapter.VH>() {
        inner class VH(val b: ItemOnboardingBinding) : RecyclerView.ViewHolder(b.root)

        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int) =
            VH(ItemOnboardingBinding.inflate(LayoutInflater.from(parent.context), parent, false))

        override fun onBindViewHolder(holder: VH, position: Int) {
            val s = slides[position]
            holder.b.imgDino.setImageResource(s.image)
            holder.b.tvTitle.setText(s.title)
            holder.b.tvDesc.setText(s.desc)
        }

        override fun getItemCount() = slides.size
    }
}
