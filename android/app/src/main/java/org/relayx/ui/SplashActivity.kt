package org.relayx.ui

import android.content.Intent
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.animation.DecelerateInterpolator
import androidx.appcompat.app.AppCompatActivity
import org.relayx.R
import org.relayx.app.DinoRuntime
import org.relayx.databinding.ActivitySplashBinding

/** Brand splash. Animates the wordmark, starts identity loading in parallel, then routes onward. */
class SplashActivity : AppCompatActivity() {

    private val handler = Handler(Looper.getMainLooper())
    private val route = Runnable {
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

        binding.tvWordmark.animate()
            .alpha(1f).translationY(0f).setDuration(600)
            .setInterpolator(DecelerateInterpolator()).start()
        binding.tvTagline.animate()
            .alpha(1f).setStartDelay(350).setDuration(600).start()

        // Warm up identity/native node while the splash is visible.
        DinoRuntime.initialize()
        handler.postDelayed(route, 1500)
    }

    override fun onDestroy() {
        handler.removeCallbacks(route)
        super.onDestroy()
    }
}
