package org.relayx.ui

import android.animation.ValueAnimator
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.util.AttributeSet
import android.view.Gravity
import android.view.View
import android.view.animation.DecelerateInterpolator
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import androidx.core.content.ContextCompat
import androidx.core.view.ViewCompat
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat
import org.relayx.R

/**
 * Floating Animated Bottom Navigation Bar with centered top curved notch
 * and a smooth sliding unified colorless glassmorphism indicator.
 */
class FloatingBottomNavView @JvmOverloads constructor(
    context: Context,
    attrs: AttributeSet? = null,
    defStyleAttr: Int = 0
) : FrameLayout(context, attrs, defStyleAttr) {

    data class NavItem(val id: Int, val titleRes: Int, val iconRes: Int)

    private val items = listOf(
        NavItem(R.id.homeFragment, R.string.nav_home, R.drawable.ic_nav_home),
        NavItem(R.id.alertsFragment, R.string.nav_alerts, R.drawable.ic_nav_alerts),
        NavItem(R.id.networkFragment, R.string.nav_network, R.drawable.ic_nav_network),
        NavItem(R.id.activityFragment, R.string.nav_activity, R.drawable.ic_nav_activity),
        NavItem(R.id.settingsFragment, R.string.nav_settings, R.drawable.ic_nav_settings)
    )

    private val density = resources.displayMetrics.density
    private val bumpHeightPx = 10f * density
    private val bumpRadiusPx = 34f * density
    private val cornerRadiusPx = 28f * density
    private val indicatorSizePx = (42f * density).toInt()

    private val bgPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.WHITE
        style = Paint.Style.FILL
        setShadowLayer(16f * density, 0f, 6f * density, 0x1A000000)
    }

    private val glassFillPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.argb(24, 0, 0, 0) // Neutral translucent glass fill
        style = Paint.Style.FILL
    }

    private val glassStrokePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.argb(70, 255, 255, 255) // Fine translucent glass border
        style = Paint.Style.STROKE
        strokeWidth = 1.2f * density
    }

    private val glassHighlightPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.argb(100, 255, 255, 255) // Specular highlight
        style = Paint.Style.STROKE
        strokeWidth = 1.8f * density
        strokeCap = Paint.Cap.ROUND
    }

    private val bgPath = Path()
    private val unifiedIndicatorPath = Path()
    private val highlightPath = Path()

    private var activeLocalCenterX = 0f
    private var selectedIndex = 0
    private var animator: ValueAnimator? = null

    private val itemsContainer: LinearLayout
    private val itemViews = mutableListOf<View>()
    private val iconViews = mutableListOf<ImageView>()
    private val labelViews = mutableListOf<TextView>()

    private var onItemSelectedListener: ((Int) -> Boolean)? = null
    private var onItemReselectedListener: ((Int) -> Unit)? = null

    init {
        setWillNotDraw(false)
        setLayerType(LAYER_TYPE_SOFTWARE, null)

        val paddingH = (12 * density).toInt()
        val paddingV = (6 * density).toInt()
        setPadding(paddingH, paddingV, paddingH, paddingV)

        // Tab items container
        itemsContainer = LinearLayout(context).apply {
            orientation = LinearLayout.HORIZONTAL
            layoutParams = LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT)
            weightSum = items.size.toFloat()
        }
        addView(itemsContainer)

        setupTabs()
    }

    private fun setupTabs() {
        itemsContainer.removeAllViews()
        itemViews.clear()
        iconViews.clear()
        labelViews.clear()

        items.forEachIndexed { index, item ->
            val tabLayout = LinearLayout(context).apply {
                orientation = LinearLayout.VERTICAL
                gravity = Gravity.CENTER
                layoutParams = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1f)
                isClickable = true
                isFocusable = true
                contentDescription = context.getString(item.titleRes)
            }

            val iconView = ImageView(context).apply {
                val size = (22 * density).toInt()
                layoutParams = LinearLayout.LayoutParams(size, size).apply {
                    gravity = Gravity.CENTER_HORIZONTAL
                    topMargin = (4 * density).toInt()
                }
                setImageResource(item.iconRes)
            }

            val labelView = TextView(context).apply {
                layoutParams = LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.WRAP_CONTENT,
                    LinearLayout.LayoutParams.WRAP_CONTENT
                ).apply {
                    gravity = Gravity.CENTER_HORIZONTAL
                    topMargin = (3 * density).toInt()
                }
                setText(item.titleRes)
                textSize = 11f
                maxLines = 1
            }

            tabLayout.addView(iconView)
            tabLayout.addView(labelView)

            tabLayout.setOnClickListener {
                if (selectedIndex == index) {
                    onItemReselectedListener?.invoke(item.id)
                } else {
                    val handled = onItemSelectedListener?.invoke(item.id) ?: true
                    if (handled) {
                        setSelectedIndex(index, animate = true)
                    }
                }
            }

            ViewCompat.setAccessibilityDelegate(tabLayout, object : androidx.core.view.AccessibilityDelegateCompat() {
                override fun onInitializeAccessibilityNodeInfo(host: View, info: AccessibilityNodeInfoCompat) {
                    super.onInitializeAccessibilityNodeInfo(host, info)
                    info.className = "android.widget.Button"
                    info.isSelected = (selectedIndex == index)
                }
            })

            itemsContainer.addView(tabLayout)
            itemViews.add(tabLayout)
            iconViews.add(iconView)
            labelViews.add(labelView)
        }

        updateTabStyles()
    }

    private fun getTabLocalCenterX(index: Int): Float {
        if (itemViews.isEmpty() || index !in itemViews.indices) return 0f
        val tab = itemViews[index]
        return tab.left + tab.width / 2f
    }

    private fun getTabLocalCenterY(index: Int): Float {
        if (itemViews.isEmpty() || index !in itemViews.indices) return 0f
        val tab = itemViews[index]
        val icon = iconViews.getOrNull(index) ?: return tab.top + tab.height / 2f
        return tab.top + icon.top + icon.height / 2f
    }

    override fun onLayout(changed: Boolean, left: Int, top: Int, right: Int, bottom: Int) {
        super.onLayout(changed, left, top, right, bottom)
        if (itemViews.isNotEmpty() && selectedIndex in itemViews.indices) {
            val tabLocalCenter = getTabLocalCenterX(selectedIndex)
            activeLocalCenterX = tabLocalCenter
            invalidate()
        }
    }

    fun setOnItemSelectedListener(listener: ((itemId: Int) -> Boolean)?) {
        onItemSelectedListener = listener
    }

    fun setOnItemReselectedListener(listener: ((itemId: Int) -> Unit)?) {
        onItemReselectedListener = listener
    }

    var selectedItemId: Int
        get() = items.getOrNull(selectedIndex)?.id ?: R.id.homeFragment
        set(id) {
            val idx = items.indexOfFirst { it.id == id }
            if (idx >= 0 && idx != selectedIndex) {
                setSelectedIndex(idx, animate = true)
            }
        }

    fun setSelectedItemId(id: Int, animate: Boolean) {
        val idx = items.indexOfFirst { it.id == id }
        if (idx >= 0) {
            setSelectedIndex(idx, animate)
        }
    }

    private fun setSelectedIndex(newIndex: Int, animate: Boolean) {
        if (newIndex !in items.indices) return
        selectedIndex = newIndex

        val startX = activeLocalCenterX
        val endX = getTabLocalCenterX(newIndex)

        animator?.cancel()

        if (animate && width > 0 && startX != endX) {
            animator = ValueAnimator.ofFloat(startX, endX).apply {
                duration = 240
                interpolator = DecelerateInterpolator(1.5f)
                addUpdateListener { anim ->
                    activeLocalCenterX = anim.animatedValue as Float
                    invalidate()
                }
                start()
            }
        } else {
            activeLocalCenterX = endX
            invalidate()
        }

        updateTabStyles()
    }

    private fun updateTabStyles() {
        val activeColor = ContextCompat.getColor(context, R.color.text_primary)
        val inactiveColor = ContextCompat.getColor(context, R.color.text_secondary)

        items.indices.forEach { idx ->
            val isSelected = (idx == selectedIndex)
            val icon = iconViews[idx]
            val label = labelViews[idx]

            icon.setColorFilter(if (isSelected) activeColor else inactiveColor)
            label.setTextColor(if (isSelected) activeColor else inactiveColor)
            label.typeface = if (isSelected) android.graphics.Typeface.DEFAULT_BOLD else android.graphics.Typeface.DEFAULT

            itemViews[idx].isSelected = isSelected
        }
    }

    override fun onDraw(canvas: Canvas) {
        val w = width.toFloat()
        val h = height.toFloat()
        val topY = bumpHeightPx

        val r = cornerRadiusPx
        val bR = bumpRadiusPx
        val bH = bumpHeightPx

        // Compute exact horizontal center of the bump in parent canvas coordinates
        val cx = itemsContainer.left + activeLocalCenterX

        // 1. Draw base white floating container path with top curved notch
        bgPath.reset()
        bgPath.moveTo(r, topY)
        bgPath.lineTo((cx - bR).coerceAtLeast(r), topY)
        bgPath.cubicTo(cx - bR / 2f, topY, cx - bR / 2f, topY - bH, cx, topY - bH)
        bgPath.cubicTo(cx + bR / 2f, topY - bH, cx + bR / 2f, topY, (cx + bR).coerceAtMost(w - r), topY)
        bgPath.lineTo(w - r, topY)

        val rectTR = RectF(w - 2 * r, topY, w, topY + 2 * r)
        bgPath.arcTo(rectTR, 270f, 90f)

        bgPath.lineTo(w, h - r)
        val rectBR = RectF(w - 2 * r, h - 2 * r, w, h)
        bgPath.arcTo(rectBR, 0f, 90f)

        bgPath.lineTo(r, h)
        val rectBL = RectF(0f, h - 2 * r, 2 * r, h)
        bgPath.arcTo(rectBL, 90f, 90f)

        bgPath.lineTo(0f, topY + r)
        val rectTL = RectF(0f, topY, 2 * r, topY + 2 * r)
        bgPath.arcTo(rectTL, 180f, 90f)
        bgPath.close()

        canvas.drawPath(bgPath, bgPaint)

        // 2. Draw UNIFIED COLORLESS GLASSMORPHISM INDICATOR (Bump + Glass Surface as ONE connected shape)
        val cy = itemsContainer.top + getTabLocalCenterY(selectedIndex)
        val boxR = 14f * density
        val boxW = indicatorSizePx.toFloat()
        val boxH = indicatorSizePx.toFloat()
        val bLeft = cx - boxW / 2f
        val bTop = cy - boxH / 2f
        val bRight = cx + boxW / 2f
        val bBottom = cy + boxH / 2f

        unifiedIndicatorPath.reset()
        // Top curved notch portion
        unifiedIndicatorPath.moveTo((cx - bR).coerceAtLeast(r), topY)
        unifiedIndicatorPath.cubicTo(cx - bR / 2f, topY, cx - bR / 2f, topY - bH, cx, topY - bH)
        unifiedIndicatorPath.cubicTo(cx + bR / 2f, topY - bH, cx + bR / 2f, topY, (cx + bR).coerceAtMost(w - r), topY)

        // Rounded glass box surface encompassing active tab icon
        val glassBoxRect = RectF(bLeft, bTop, bRight, bBottom)
        unifiedIndicatorPath.addRoundRect(glassBoxRect, boxR, boxR, Path.Direction.CW)

        canvas.drawPath(unifiedIndicatorPath, glassFillPaint)
        canvas.drawPath(unifiedIndicatorPath, glassStrokePaint)

        // Faint specular highlight curve along upper notch
        highlightPath.reset()
        highlightPath.moveTo(cx - bR / 2f, topY - bH / 3f)
        highlightPath.cubicTo(cx - bR / 4f, topY - bH + 2f, cx + bR / 4f, topY - bH + 2f, cx + bR / 2f, topY - bH / 3f)
        canvas.drawPath(highlightPath, glassHighlightPaint)

        super.onDraw(canvas)
    }
}
