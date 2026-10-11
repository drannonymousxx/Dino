package org.relayx.ui

import android.animation.AnimatorSet
import android.animation.ObjectAnimator
import android.content.Intent
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.View
import android.view.animation.DecelerateInterpolator
import androidx.appcompat.app.AppCompatActivity
import org.relayx.R
import org.relayx.app.DinoRuntime
import org.relayx.databinding.ActivitySplashBinding

/** Brand splash. Animates the Dino wordmark letter by letter (D -> i -> n -> o), then routes onward. */
class SplashActivity : AppCompatActivity() {

    private val handler = Handler(Looper.getMainLooper())
    private var animatorSet: AnimatorSet? = null

    private var isNavigated = false

    private val route = Runnable {
        if (isFinishing || isDestroyed || isNavigated) return@Runnable
        isNavigated = true
        val next = if (DinoRuntime.isOnboardingDone()) SetupActivity::class.java else OnboardingActivity::class.java
        startActivity(Intent(this, next))
        @Suppress("DEPRECATION")
        overridePendingTransition(android.R.anim.fade_in, android.R.anim.fade_out)
        finish()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        setTheme(R.style.Theme_Dino_Splash)
        super.onCreate(savedInstanceState)
        val binding = ActivitySplashBinding.inflate(layoutInflater)
        setContentView(binding.root)

        val letters = listOf(
            binding.tvLetterD,
            binding.tvLetterI,
            binding.tvLetterN,
            binding.tvLetterO
        )

        // Initialize letters hidden with subtle downward translation and scale
        letters.forEach { view ->
            view.alpha = 0f
            view.translationY = 28f
            view.scaleX = 0.85f
            view.scaleY = 0.85f
        }

        val interpolator = DecelerateInterpolator(1.5f)
        val animators = letters.mapIndexed { index, view ->
            val alphaAnim = ObjectAnimator.ofFloat(view, View.ALPHA, 0f, 1f)
            val transYAnim = ObjectAnimator.ofFloat(view, View.TRANSLATION_Y, 28f, 0f)
            val scaleXAnim = ObjectAnimator.ofFloat(view, View.SCALE_X, 0.85f, 1.0f)
            val scaleYAnim = ObjectAnimator.ofFloat(view, View.SCALE_Y, 0.85f, 1.0f)

            AnimatorSet().apply {
                playTogether(alphaAnim, transYAnim, scaleXAnim, scaleYAnim)
                duration = 380
                startDelay = 150L + (index * 220L) // Staggered order: D (150ms), i (370ms), n (590ms), o (810ms, finishes 1190ms)
                this.interpolator = interpolator
            }
        }

        animatorSet = AnimatorSet().apply {
            playTogether(animators)
            start()
        }

        // Warm up identity/native node while the splash is visible.
        DinoRuntime.initialize()
        // Deliberate 3-second splash duration: animation completes at ~1.2s, holds wordmark until 3.0s, then transitions
        handler.postDelayed(route, 3000L)
    }

    override fun onDestroy() {
        animatorSet?.cancel()
        handler.removeCallbacks(route)
        super.onDestroy()
    }

}
