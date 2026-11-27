import android.animation.TimeInterpolator;
import android.animation.ValueAnimator;
import android.app.Activity;
import android.app.Application;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.Configuration;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.view.animation.AccelerateDecelerateInterpolator;
import android.view.animation.PathInterpolator;
import android.widget.LinearLayout;
import android.widget.TextView;
import androidx.preference.Preference;
import androidx.preference.PreferenceViewHolder;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.Collection;
import java.util.List;
import java.util.Map;

/**
 * Default-package class named "onResume" so existing DEXes can invoke it via
 * Class.forName("onResume").newInstance() with ZERO DEX table shifts and 100% in-place patching:
 *   - new onResume().toString() -> injects HyperOS-style Zoom Animation Speed pill slider in General settings
 *   - new onResume().hashCode() -> returns active zoom duration in ms (continuous 160..620 ms)
 */
public final class onResume {
    private static final String PREF_FILE = "peridot_sat_prefs";
    private static final String PREF_KEY_MS = "zoom_speed_ms";
    private static final String PREF_KEY_SMOOTH_ZOOM = "smooth_zoom_v36";
    private static final String PREF_ITEM_KEY = "pref_peridot_zoom_speed";

    private static final int[] MAGNET_MS = new int[] { 160, 300, 600, 1000 };
    private static final float[] MAGNET_POS = new float[] { 0.0f, 1.0f / 3.0f, 2.0f / 3.0f, 1.0f };
    private static final String[] MAGNET_LABELS = new String[] { "Fast", "Balanced", "Smooth", "Super Smooth" };
    private static final int MIN_MS = 160;
    private static final int DEFAULT_MS = 300; // Balanced (mirip bawaan Xiaomi)
    private static final int MAX_MS = 1000;
    private static final float MAGNET_RADIUS = 0.04f; // +/- 4% magnetic snap zone

    public static volatile long sDurationMs = DEFAULT_MS;
    public static volatile boolean sSmoothZoomV36 = true; // ON = v3.6.1, OFF = v3.5
    private static volatile boolean sLoaded = false;

    // Exact easing curve from SmoothCam_v4_LiquidGlass (v3.6.1): cubic-bezier(0.42, 0.0, 0.2, 1.0)
    private static final PathInterpolator SMOOTH_CAM_CURVE =
        new PathInterpolator(0.42f, 0f, 0.2f, 1f);

    // Cached v3.5 easing curve: FastOutSlowInInterpolator (fallback AccelerateDecelerateInterpolator)
    private static volatile TimeInterpolator sV35Curve = null;

    private static TimeInterpolator getV35Curve() {
        TimeInterpolator c = sV35Curve;
        if (c != null) return c;
        try {
            Object inst = Class.forName("androidx.interpolator.view.animation.FastOutSlowInInterpolator")
                .getDeclaredConstructor().newInstance();
            if (inst instanceof TimeInterpolator) {
                c = (TimeInterpolator) inst;
            }
        } catch (Throwable ignored) {}
        if (c == null) {
            c = new AccelerateDecelerateInterpolator();
        }
        sV35Curve = c;
        return c;
    }

    public onResume() {}

    @Override
    public int hashCode() {
        return (int) get();
    }

    @Override
    public boolean equals(Object obj) {
        if (obj instanceof ValueAnimator) {
            ValueAnimator va = (ValueAnimator) obj;
            long baseMs = get();
            if (!sSmoothZoomV36) {
                // Smooth Zoom OFF -> v3.5 method & easing curve (flat duration + FastOutSlowIn)
                va.setInterpolator(getV35Curve());
                va.setDuration(baseMs);
                return true;
            }
            // Smooth Zoom ON -> v3.6.1 method & easing curve (delta-scaled duration + SmoothCam curve)
            long dur = baseMs;
            try {
                va.setInterpolator(null);
                va.setCurrentFraction(0f);
                Object o0 = va.getAnimatedValue();
                va.setCurrentFraction(1f);
                Object o1 = va.getAnimatedValue();
                va.setCurrentFraction(0f);
                if (o0 instanceof Float && o1 instanceof Float) {
                    float delta = Math.abs(((Float) o1) - ((Float) o0));
                    if (delta > 1f) {
                        float factor = delta / 240f;
                        if (factor < 0.80f) factor = 0.80f;
                        if (factor > 2.20f) factor = 2.20f;
                        dur = Math.max(140L, Math.round(baseMs * factor));
                    }
                }
            } catch (Throwable ignored) {}
            va.setInterpolator(SMOOTH_CAM_CURVE);
            va.setDuration(dur);
        }
        return true;
    }

    @Override
    public String toString() {
        run();
        return "";
    }

    public static int fracToMs(float f) {
        if (f <= 0f) return MIN_MS;
        if (f >= 1f) return MAX_MS;
        for (int i = 0; i < MAGNET_POS.length - 1; i++) {
            if (f <= MAGNET_POS[i + 1]) {
                float t = (f - MAGNET_POS[i]) / (MAGNET_POS[i + 1] - MAGNET_POS[i]);
                return Math.round(MAGNET_MS[i] + t * (MAGNET_MS[i + 1] - MAGNET_MS[i]));
            }
        }
        return MAX_MS;
    }

    public static float msToFrac(int ms) {
        if (ms <= MIN_MS) return 0f;
        if (ms >= MAX_MS) return 1f;
        for (int i = 0; i < MAGNET_MS.length - 1; i++) {
            if (ms <= MAGNET_MS[i + 1]) {
                float t = (float) (ms - MAGNET_MS[i]) / (float) (MAGNET_MS[i + 1] - MAGNET_MS[i]);
                return MAGNET_POS[i] + t * (MAGNET_POS[i + 1] - MAGNET_POS[i]);
            }
        }
        return 1f;
    }

    public static String msToBadge(int ms) {
        for (int i = 0; i < MAGNET_MS.length; i++) {
            if (ms == MAGNET_MS[i]) return MAGNET_LABELS[i] + " \u00B7 " + ms + " ms";
        }
        return "Custom \u00B7 " + ms + " ms";
    }

    public static int clampMs(int ms) {
        if (ms < MIN_MS) return MIN_MS;
        if (ms > MAX_MS) return MAX_MS;
        return ms;
    }

    public static long get() {
        if (!sLoaded) {
            try {
                Class<?> at = Class.forName("android.app.ActivityThread");
                Application app = (Application) at.getMethod("currentApplication").invoke(null);
                if (app != null) {
                    SharedPreferences sp = app.getSharedPreferences(PREF_FILE, Context.MODE_PRIVATE);
                    int ms = sp.getInt(PREF_KEY_MS, DEFAULT_MS);
                    sDurationMs = clampMs(ms);
                    sSmoothZoomV36 = sp.getBoolean(PREF_KEY_SMOOTH_ZOOM, true);
                    sLoaded = true;
                }
            } catch (Throwable ignored) {
            }
        }
        return sDurationMs;
    }

    public static void run() {
        try {
            Class<?> atCls = Class.forName("android.app.ActivityThread");
            Object at = atCls.getMethod("currentActivityThread").invoke(null);
            if (at == null) return;
            Field fAct = atCls.getDeclaredField("mActivities");
            fAct.setAccessible(true);
            Object mapObj = fAct.get(at);
            if (!(mapObj instanceof Map)) return;
            Collection<?> recs = ((Map<?, ?>) mapObj).values();
            for (Object rec : recs) {
                if (rec == null) continue;
                try {
                    Field fA = rec.getClass().getDeclaredField("activity");
                    fA.setAccessible(true);
                    Object act = fA.get(rec);
                    if (act == null) continue;
                    String aname = act.getClass().getName();
                    if (!aname.contains("Preference")) continue;
                    boolean ok = false;
                    try {
                        Method getFm = act.getClass().getMethod("getSupportFragmentManager");
                        Object fm = getFm.invoke(act);
                        if (fm != null) {
                            scanFragments(fm, 0);
                            ok = true;
                        }
                    } catch (Throwable ignored) {}
                    if (!ok && act instanceof Activity) {
                        injectViaDecorView((Activity) act, 0);
                    }
                } catch (Throwable ignored) {}
            }
        } catch (Throwable ignored) {
        }
    }

    private static void scanFragments(Object fm, int depth) {
        if (fm == null || depth > 4) return;
        try {
            Method getFrags = fm.getClass().getMethod("getFragments");
            Object listObj = getFrags.invoke(fm);
            if (!(listObj instanceof List)) return;
            for (Object frag : (List<?>) listObj) {
                if (frag == null) continue;
                String fn = frag.getClass().getName();
                if (fn.contains("CameraCommonPreferenceFragment") || fn.contains("CameraPreferenceFragment")) {
                    run(frag);
                }
                try {
                    Method getChildFm = frag.getClass().getMethod("getChildFragmentManager");
                    Object cfm = getChildFm.invoke(frag);
                    if (cfm != null) scanFragments(cfm, depth + 1);
                } catch (Throwable ignored) {}
            }
        } catch (Throwable ignored) {
        }
    }

    public static void run(Object fragment) {
        if (fragment == null) return;
        try {
            Method getScreen = fragment.getClass().getMethod("getPreferenceScreen");
            Object screen = getScreen.invoke(fragment);
            if (screen == null) return;

            Method findPref = screen.getClass().getMethod("findPreference", CharSequence.class);
            if (findPref.invoke(screen, PREF_ITEM_KEY) != null) return;

            Context ctx = null;
            try {
                Method getCtx = fragment.getClass().getMethod("getContext");
                ctx = (Context) getCtx.invoke(fragment);
            } catch (Throwable ignored) {}
            if (ctx == null) {
                Method getCtx2 = screen.getClass().getMethod("getContext");
                ctx = (Context) getCtx2.invoke(screen);
            }
            if (ctx == null) return;

            SharedPreferences sp = ctx.getSharedPreferences(PREF_FILE, Context.MODE_PRIVATE);
            int curMs = clampMs(sp.getInt(PREF_KEY_MS, DEFAULT_MS));
            sDurationMs = curMs;
            sSmoothZoomV36 = sp.getBoolean(PREF_KEY_SMOOTH_ZOOM, true);
            sLoaded = true;

            ZoomSliderPreference pref = new ZoomSliderPreference(ctx);
            pref.setKey(PREF_ITEM_KEY);
            pref.setOrder(-1000);
            pref.setSelectable(false);
            pref.setPersistent(false);
            pref.setLayoutResource(android.R.layout.activity_list_item);

            Object targetGroup = screen;
            String clsName = fragment.getClass().getName();
            if (!clsName.contains("CameraCommonPreferenceFragment")) {
                targetGroup = null;
                String[] catKeys = new String[] {
                    "category_common_setting_group1",
                    "category_advance_setting",
                    "category_other_setting"
                };
                for (String k : catKeys) {
                    Object cat = findPref.invoke(screen, k);
                    if (cat != null) {
                        targetGroup = cat;
                        break;
                    }
                }
                if (targetGroup == null) return;
            }

            Method addPref = targetGroup.getClass().getMethod("addPreference", Preference.class);
            addPref.invoke(targetGroup, pref);
            Log.i("PeridotSlider", "Injected HyperOS zoom pill slider into " + clsName);
        } catch (NoSuchMethodException e) {
            // R8-obfuscated androidx.preference fallback (e.g. HyperOS 4 Camera 6.6)
            injectViaViewGroup(fragment, 0);
        } catch (Throwable ignored) {
            // Transient lifecycle state (e.g. PreferenceManager null before attach) - do NOT double-inject
        }
    }

    private static final int CARD_TAG = 0x50455249; // 'PERI'

    private static void collectListContainers(View v, List<View> out) {
        if (v == null) return;
        if (v.getId() == android.R.id.list_container && v.getParent() instanceof ViewGroup) {
            if (!out.contains(v)) out.add(v);
            return;
        }
        if (v instanceof ViewGroup) {
            ViewGroup vg = (ViewGroup) v;
            for (int i = 0; i < vg.getChildCount(); i++) {
                collectListContainers(vg.getChildAt(i), out);
            }
        }
    }

    private static boolean hasGeneralText(View v) {
        if (v instanceof TextView) {
            CharSequence cs = ((TextView) v).getText();
            if (cs != null) {
                String s = cs.toString().toLowerCase();
                if (s.contains("gridline") || s.contains("shutter sound") || s.contains("preserve setting") ||
                    s.contains("feature layout") || s.contains("aod recording") || s.contains("garis kisi") ||
                    s.contains("suara rana") || s.contains("tata letak") || s.contains("pertahankan")) {
                    return true;
                }
            }
        }
        if (v instanceof ViewGroup) {
            ViewGroup vg = (ViewGroup) v;
            for (int i = 0; i < vg.getChildCount(); i++) {
                if (hasGeneralText(vg.getChildAt(i))) return true;
            }
        }
        return false;
    }

    private static void injectViaDecorView(final Activity act, final int attempt) {
        if (act == null || act.isFinishing() || attempt > 12) return;
        View decor = act.getWindow() != null ? act.getWindow().getDecorView() : null;
        if (decor == null) return;
        if (decor.findViewWithTag(CARD_TAG) != null) return; // already injected

        java.util.ArrayList<View> containers = new java.util.ArrayList<View>();
        collectListContainers(decor, containers);

        View targetList = null;
        for (View lc : containers) {
            if (hasGeneralText(lc)) {
                targetList = lc;
                break;
            }
        }
        if (targetList == null && containers.size() >= 3) {
            targetList = containers.get(containers.size() - 1);
        }

        if (targetList == null || !(targetList.getParent() instanceof ViewGroup)) {
            new Handler(Looper.getMainLooper()).postDelayed(new Runnable() {
                @Override
                public void run() {
                    injectViaDecorView(act, attempt + 1);
                }
            }, 150L);
            return;
        }

        ViewGroup parent = (ViewGroup) targetList.getParent();
        Context ctx = parent.getContext();
        int nightMode = ctx.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK;
        boolean isDark = (nightMode == Configuration.UI_MODE_NIGHT_YES);

        LinearLayout card = new LinearLayout(ctx);
        card.setTag(CARD_TAG);
        card.setOrientation(LinearLayout.VERTICAL);
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dpStatic(ctx, 20));
        bg.setColor(isDark ? Color.parseColor("#1C1C1E") : Color.WHITE);
        card.setBackground(bg);

        buildSliderContent(ctx, card, isDark);

        LinearLayout.LayoutParams cardLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        int hm = dpStatic(ctx, 13);
        cardLp.setMargins(hm, dpStatic(ctx, 8), hm, dpStatic(ctx, 6));

        if (parent instanceof LinearLayout) {
            ((LinearLayout) parent).setOrientation(LinearLayout.VERTICAL);
            parent.addView(card, 0, cardLp);
        } else {
            int idx = parent.indexOfChild(targetList);
            ViewGroup.LayoutParams origLp = targetList.getLayoutParams();
            parent.removeViewAt(idx);
            LinearLayout wrapper = new LinearLayout(ctx);
            wrapper.setOrientation(LinearLayout.VERTICAL);
            wrapper.addView(card, cardLp);
            wrapper.addView(targetList, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
            parent.addView(wrapper, idx, origLp != null ? origLp :
                new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        }
        Log.i("PeridotSlider", "Injected HyperOS zoom pill slider via DecorView (containers=" + containers.size() + ")");
    }

    private static View getFragmentViewSafe(Object fragment) {
        try {
            Method gv = fragment.getClass().getMethod("getView");
            Object v = gv.invoke(fragment);
            if (v instanceof View) return (View) v;
        } catch (Throwable ignored) {}
        // Fallback: scan superclass fields for View mView
        Class<?> c = fragment.getClass();
        while (c != null && c != Object.class) {
            for (Field f : c.getDeclaredFields()) {
                if (f.getType() == View.class) {
                    try {
                        f.setAccessible(true);
                        Object v = f.get(fragment);
                        if (v instanceof ViewGroup) return (View) v;
                    } catch (Throwable ignored) {}
                }
            }
            c = c.getSuperclass();
        }
        return null;
    }

    private static void injectViaViewGroup(final Object fragment, final int attempt) {
        if (fragment == null || attempt > 6) return;
        String clsName = fragment.getClass().getName();
        if (!clsName.contains("CameraCommonPreferenceFragment")) return;

        View rootV = getFragmentViewSafe(fragment);
        if (!(rootV instanceof ViewGroup)) {
            new Handler(Looper.getMainLooper()).postDelayed(new Runnable() {
                @Override
                public void run() {
                    injectViaViewGroup(fragment, attempt + 1);
                }
            }, 80L);
            return;
        }

        ViewGroup vg = (ViewGroup) rootV;
        if (vg.findViewWithTag(CARD_TAG) != null) return;

        // Find the LinearLayout holding android.R.id.list_container
        LinearLayout host = null;
        View listCont = vg.findViewById(android.R.id.list_container);
        if (listCont != null && listCont.getParent() instanceof LinearLayout) {
            host = (LinearLayout) listCont.getParent();
        } else if (vg instanceof LinearLayout) {
            host = (LinearLayout) vg;
        }
        if (host == null) return;

        Context ctx = host.getContext();
        int nightMode = ctx.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK;
        boolean isDark = (nightMode == Configuration.UI_MODE_NIGHT_YES);

        LinearLayout card = new LinearLayout(ctx);
        card.setTag(CARD_TAG);
        card.setOrientation(LinearLayout.VERTICAL);
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dpStatic(ctx, 20));
        bg.setColor(isDark ? Color.parseColor("#1C1C1E") : Color.WHITE);
        card.setBackground(bg);

        buildSliderContent(ctx, card, isDark);

        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        int hm = dpStatic(ctx, 13);
        lp.setMargins(hm, dpStatic(ctx, 8), hm, dpStatic(ctx, 6));
        host.addView(card, 0, lp);
        Log.i("PeridotSlider", "Injected HyperOS zoom pill slider via ViewGroup into " + clsName);
    }

    private static int dpStatic(Context ctx, int v) {
        return (int) TypedValue.applyDimension(
            TypedValue.COMPLEX_UNIT_DIP, v, ctx.getResources().getDisplayMetrics());
    }

    private static void buildSliderContent(Context ctx, ViewGroup root, boolean isDark) {
        root.setTag(CARD_TAG);
        int primaryText = isDark ? Color.parseColor("#F2FFFFFF") : Color.parseColor("#E6000000");
        int secondaryText = isDark ? Color.parseColor("#80FFFFFF") : Color.parseColor("#80000000");
        int accentColor = Color.parseColor("#3482FF");

        if (root instanceof LinearLayout) {
            ((LinearLayout) root).setOrientation(LinearLayout.VERTICAL);
        }
        root.removeAllViews();
        root.setPadding(dpStatic(ctx, 18), dpStatic(ctx, 16), dpStatic(ctx, 18), dpStatic(ctx, 14));

        final SharedPreferences sp = ctx.getSharedPreferences(PREF_FILE, Context.MODE_PRIVATE);
        int savedMs = clampMs(sp.getInt(PREF_KEY_MS, DEFAULT_MS));
        boolean savedSmooth = sp.getBoolean(PREF_KEY_SMOOTH_ZOOM, true);
        sDurationMs = savedMs;
        sSmoothZoomV36 = savedSmooth;
        sLoaded = true;

        // 1. Smooth Zoom toggle row (above Zoom Animation Speed slider)
        LinearLayout toggleRow = new LinearLayout(ctx);
        toggleRow.setOrientation(LinearLayout.HORIZONTAL);
        toggleRow.setGravity(Gravity.CENTER_VERTICAL);
        toggleRow.setClickable(true);

        LinearLayout toggleTextCol = new LinearLayout(ctx);
        toggleTextCol.setOrientation(LinearLayout.VERTICAL);

        TextView toggleTitle = new TextView(ctx);
        toggleTitle.setText("Smooth zoom");
        toggleTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        toggleTitle.setTypeface(Typeface.DEFAULT_BOLD);
        toggleTitle.setTextColor(primaryText);
        toggleTextCol.addView(toggleTitle);

        final TextView toggleSub = new TextView(ctx);
        toggleSub.setText(savedSmooth ? "Smooth animation" : "Default animation");
        toggleSub.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        toggleSub.setTextColor(savedSmooth ? accentColor : secondaryText);
        LinearLayout.LayoutParams subLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        subLp.topMargin = dpStatic(ctx, 2);
        toggleTextCol.addView(toggleSub, subLp);

        LinearLayout.LayoutParams colLp = new LinearLayout.LayoutParams(
            0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        colLp.rightMargin = dpStatic(ctx, 12);
        toggleRow.addView(toggleTextCol, colLp);

        final HyperOsSwitchView smoothSwitch = new HyperOsSwitchView(ctx, isDark);
        smoothSwitch.setChecked(savedSmooth, false);
        toggleRow.addView(smoothSwitch);

        final int subActiveCol = accentColor;
        final int subInactiveCol = secondaryText;
        View.OnClickListener toggleClick = new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                boolean next = !smoothSwitch.isChecked();
                v.performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
                smoothSwitch.setChecked(next, true);
                sSmoothZoomV36 = next;
                sLoaded = true;
                sp.edit().putBoolean(PREF_KEY_SMOOTH_ZOOM, next).apply();
                toggleSub.setText(next ? "Smooth animation" : "Default animation");
                toggleSub.setTextColor(next ? subActiveCol : subInactiveCol);
            }
        };
        toggleRow.setOnClickListener(toggleClick);
        smoothSwitch.setOnClickListener(toggleClick);

        root.addView(toggleRow, new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        // Subtle HyperOS hairline divider between toggle and slider
        View divider = new View(ctx);
        divider.setBackgroundColor(isDark ? Color.parseColor("#1AFFFFFF") : Color.parseColor("#14000000"));
        LinearLayout.LayoutParams divLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, Math.max(1, dpStatic(ctx, 1)));
        divLp.topMargin = dpStatic(ctx, 12);
        divLp.bottomMargin = dpStatic(ctx, 12);
        root.addView(divider, divLp);

        // 2. Zoom animation speed header + slider
        LinearLayout header = new LinearLayout(ctx);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);

        TextView title = new TextView(ctx);
        title.setText("Zoom animation speed");
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setTextColor(primaryText);
        header.addView(title, new LinearLayout.LayoutParams(
            0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        final TextView badge = new TextView(ctx);
        badge.setText(msToBadge(savedMs));
        badge.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        badge.setTypeface(Typeface.DEFAULT_BOLD);
        badge.setTextColor(accentColor);
        header.addView(badge);

        LinearLayout.LayoutParams hdrLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        hdrLp.bottomMargin = dpStatic(ctx, 12);
        root.addView(header, hdrLp);

        final HyperOsSliderView slider = new HyperOsSliderView(ctx, isDark);
        slider.setFraction(msToFrac(savedMs), false);
        LinearLayout.LayoutParams sliderLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        sliderLp.bottomMargin = dpStatic(ctx, 8);
        root.addView(slider, sliderLp);

        LinearLayout labelsRow = new LinearLayout(ctx);
        labelsRow.setOrientation(LinearLayout.HORIZONTAL);
        labelsRow.setPadding(dpStatic(ctx, 2), 0, dpStatic(ctx, 2), 0);

        int[] gravities = new int[] { Gravity.START, Gravity.CENTER_HORIZONTAL, Gravity.CENTER_HORIZONTAL, Gravity.END };
        float[] weights = new float[] { 0.85f, 1.05f, 0.95f, 1.15f };
        final TextView[] lblViews = new TextView[4];
        final int activeCol = accentColor;
        final int inactiveCol = secondaryText;

        for (int i = 0; i < 4; i++) {
            final int idx = i;
            TextView tv = new TextView(ctx);
            tv.setText(MAGNET_LABELS[i]);
            tv.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
            tv.setSingleLine(true);
            tv.setGravity(gravities[i]);
            boolean isHit = (savedMs == MAGNET_MS[i]);
            tv.setTextColor(isHit ? activeCol : inactiveCol);
            tv.setTypeface(isHit ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
            tv.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    v.performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
                    slider.setFraction(MAGNET_POS[idx], true);
                }
            });
            labelsRow.addView(tv, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, weights[i]));
            lblViews[i] = tv;
        }
        root.addView(labelsRow, new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        slider.setOnValueChangeListener(new HyperOsSliderView.OnValueChangeListener() {
            @Override
            public void onChanged(float f, int ms, boolean fromUser) {
                sDurationMs = ms;
                sLoaded = true;
                badge.setText(msToBadge(ms));
                for (int i = 0; i < 4; i++) {
                    boolean isHit = (ms == MAGNET_MS[i]);
                    lblViews[i].setTextColor(isHit ? activeCol : inactiveCol);
                    lblViews[i].setTypeface(isHit ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
                }
                if (fromUser) {
                    sp.edit().putInt(PREF_KEY_MS, ms).apply();
                }
            }
        });
    }

    /**
     * Native HyperOS-style thick capsule slider with embedded white circular knob,
     * continuous variable range (160..620 ms), and magnetic detents + haptic tick at Fast / Balanced / Super Smooth.
     */
    public static final class HyperOsSliderView extends View {
        public interface OnValueChangeListener {
            void onChanged(float frac, int ms, boolean fromUser);
        }

        private final Paint trackPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint thumbPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint dotPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final RectF trackRect = new RectF();
        private final RectF fillRect = new RectF();
        private final float barH;
        private final float dotR;
        private final float dotClear;
        private final float thumbInset;
        private final int measureH;

        private float frac = 0.5f;
        private int lastMagnet = 1;
        private OnValueChangeListener listener;

        public HyperOsSliderView(Context ctx, boolean isDark) {
            super(ctx);
            float d = ctx.getResources().getDisplayMetrics().density;
            this.barH = 28f * d;
            this.dotR = 2.2f * d;
            this.dotClear = 6f * d;
            this.thumbInset = 4f * d;
            this.measureH = Math.round(34f * d);

            trackPaint.setStyle(Paint.Style.FILL);
            trackPaint.setColor(isDark ? Color.parseColor("#2E2E32") : Color.parseColor("#EDEDED"));

            fillPaint.setStyle(Paint.Style.FILL);
            fillPaint.setColor(Color.parseColor("#3482FF"));

            thumbPaint.setStyle(Paint.Style.FILL);
            thumbPaint.setColor(Color.WHITE);

            dotPaint.setStyle(Paint.Style.FILL);
            dotPaint.setColor(isDark ? Color.parseColor("#4DFFFFFF") : Color.parseColor("#33000000"));
        }

        public void setOnValueChangeListener(OnValueChangeListener l) {
            this.listener = l;
        }

        public void setFraction(float f, boolean notify) {
            if (f < 0f) f = 0f;
            if (f > 1f) f = 1f;
            this.frac = f;
            this.lastMagnet = detectMagnet(f);
            invalidate();
            if (notify && listener != null) {
                listener.onChanged(frac, fracToMs(frac), true);
            }
        }

        private int detectMagnet(float f) {
            for (int i = 0; i < MAGNET_POS.length; i++) {
                if (Math.abs(f - MAGNET_POS[i]) <= MAGNET_RADIUS) return i;
            }
            return -1;
        }

        @Override
        protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
            setMeasuredDimension(MeasureSpec.getSize(widthMeasureSpec), measureH);
        }

        @Override
        protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            float w = getWidth();
            float h = getHeight();
            if (w <= 0 || h <= 0) return;

            float top = (h - barH) * 0.5f;
            float bottom = top + barH;
            float radius = barH * 0.5f;
            float usable = w - barH;

            // 1. Background capsule track
            trackRect.set(0f, top, w, bottom);
            canvas.drawRoundRect(trackRect, radius, radius, trackPaint);

            // 2. Active blue capsule fill (minimum width = barH so thumb always sits neatly inside)
            float fillRight = barH + frac * usable;
            fillRect.set(0f, top, fillRight, bottom);
            canvas.drawRoundRect(fillRect, radius, radius, fillPaint);

            // 3. Subtle interior magnet dots (Balanced 33% & Smooth 67%) on unfilled track
            float cy = top + radius;
            for (int i = 1; i < MAGNET_POS.length - 1; i++) {
                float dotX = radius + MAGNET_POS[i] * usable;
                if (fillRight < dotX - dotClear) {
                    canvas.drawCircle(dotX, cy, dotR, dotPaint);
                }
            }

            // 4. Crisp white circular thumb nestled inside the right end of the blue capsule
            canvas.drawCircle(fillRight - radius, cy, radius - thumbInset, thumbPaint);
        }

        private void updateFromTouchX(float x) {
            float w = getWidth();
            float radius = barH * 0.5f;
            float usable = w - barH;
            if (usable <= 1f) return;

            float raw = (x - radius) / usable;
            if (raw < 0f) raw = 0f;
            if (raw > 1f) raw = 1f;

            // Magnetic snap to Fast / Balanced / Smooth / Super Smooth
            int hit = detectMagnet(raw);
            if (hit >= 0) {
                raw = MAGNET_POS[hit];
                if (hit != lastMagnet) {
                    performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
                }
            }
            lastMagnet = hit;

            if (Math.abs(raw - frac) > 0.0005f || hit >= 0) {
                frac = raw;
                invalidate();
                if (listener != null) {
                    listener.onChanged(frac, fracToMs(frac), true);
                }
            }
        }

        @Override
        public boolean onTouchEvent(MotionEvent event) {
            int action = event.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN) {
                ViewParent parent = getParent();
                if (parent != null) parent.requestDisallowInterceptTouchEvent(true);
                updateFromTouchX(event.getX());
                return true;
            } else if (action == MotionEvent.ACTION_MOVE) {
                updateFromTouchX(event.getX());
                return true;
            } else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
                ViewParent parent = getParent();
                if (parent != null) parent.requestDisallowInterceptTouchEvent(false);
                updateFromTouchX(event.getX());
                return true;
            }
            return super.onTouchEvent(event);
        }
    }

    /** Native HyperOS-style animated pill switch for Smooth Zoom (Smooth animation ON / Default animation OFF). */
    public static final class HyperOsSwitchView extends View {
        private final Paint trackPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint thumbPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final RectF trackRect = new RectF();
        private final int offA, offR, offG, offB;
        private final int dA, dR, dG, dB;
        private final int measureW, measureH;
        private final float thumbPad;
        private boolean checked = true;
        private float animFrac = 1f;
        private ValueAnimator anim;

        public HyperOsSwitchView(Context ctx, boolean isDark) {
            super(ctx);
            int offColor = isDark ? Color.parseColor("#3A3A3E") : Color.parseColor("#D8D8DC");
            int onColor = Color.parseColor("#3482FF");
            this.offA = Color.alpha(offColor);
            this.offR = Color.red(offColor);
            this.offG = Color.green(offColor);
            this.offB = Color.blue(offColor);
            this.dA = Color.alpha(onColor) - offA;
            this.dR = Color.red(onColor) - offR;
            this.dG = Color.green(onColor) - offG;
            this.dB = Color.blue(onColor) - offB;

            float d = ctx.getResources().getDisplayMetrics().density;
            this.measureW = Math.round(48f * d);
            this.measureH = Math.round(28f * d);
            this.thumbPad = 3f * d;

            trackPaint.setStyle(Paint.Style.FILL);
            thumbPaint.setStyle(Paint.Style.FILL);
            thumbPaint.setColor(Color.WHITE);
            setClickable(true);
        }

        public boolean isChecked() {
            return checked;
        }

        public void setChecked(boolean c, boolean animate) {
            this.checked = c;
            float target = c ? 1f : 0f;
            if (anim != null) {
                anim.cancel();
                anim = null;
            }
            if (!animate) {
                animFrac = target;
                invalidate();
                return;
            }
            anim = ValueAnimator.ofFloat(animFrac, target);
            anim.setDuration(180L);
            anim.setInterpolator(SMOOTH_CAM_CURVE);
            anim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
                @Override
                public void onAnimationUpdate(ValueAnimator a) {
                    animFrac = (Float) a.getAnimatedValue();
                    invalidate();
                }
            });
            anim.start();
        }

        @Override
        protected void onDetachedFromWindow() {
            if (anim != null) {
                anim.cancel();
                anim = null;
            }
            super.onDetachedFromWindow();
        }

        @Override
        protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
            setMeasuredDimension(measureW, measureH);
        }

        @Override
        protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            float w = getWidth();
            float h = getHeight();
            if (w <= 0 || h <= 0) return;

            float r = h * 0.5f;
            trackPaint.setColor(Color.argb(
                Math.round(offA + dA * animFrac),
                Math.round(offR + dR * animFrac),
                Math.round(offG + dG * animFrac),
                Math.round(offB + dB * animFrac)));

            trackRect.set(0f, 0f, w, h);
            canvas.drawRoundRect(trackRect, r, r, trackPaint);

            float cx = r + animFrac * (w - h);
            canvas.drawCircle(cx, r, r - thumbPad, thumbPaint);
        }
    }

    public static final class ZoomSliderPreference extends Preference {
        public ZoomSliderPreference(Context context) {
            super(context);
        }

        @Override
        public void onBindViewHolder(PreferenceViewHolder holder) {
            super.onBindViewHolder(holder);
            if (holder == null || !(holder.itemView instanceof ViewGroup)) return;
            ViewGroup root = (ViewGroup) holder.itemView;
            Context ctx = root.getContext();
            int nightMode = ctx.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK;
            boolean isDark = (nightMode == Configuration.UI_MODE_NIGHT_YES);
            buildSliderContent(ctx, root, isDark);
        }
    }
}
