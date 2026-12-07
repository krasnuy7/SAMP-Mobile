package com.gta.game.ui;

import android.app.Activity;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.animation.Animation;
import android.view.animation.AnimationUtils;
import android.widget.ProgressBar;

import androidx.constraintlayout.widget.ConstraintLayout;

import com.gta.game.R;

/**
 * Экран загрузки. Висит поверх игры, пока нативный клиент не позовёт
 * hideLoadingScreen() (в netgame.cpp это происходит ровно перед сообщением
 * «Client GTA 2.11 started»). Автоскрытия по таймеру больше нет — только
 * страховка на 45 секунд, если клиент так и не стартовал.
 */
public class LoadingScreen {

    private static final int SAFETY_TIMEOUT_MS = 45000;

    private final Activity activity;
    private final ConstraintLayout mainLayout;
    private final ProgressBar progressBar;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable safetyHide = this::hide;

    public LoadingScreen(Activity activity) {
        this.activity = activity;

        mainLayout = (ConstraintLayout) activity.getLayoutInflater()
                .inflate(R.layout.loadingscreen, null);
        activity.addContentView(mainLayout,
                new ConstraintLayout.LayoutParams(
                        ConstraintLayout.LayoutParams.MATCH_PARENT,
                        ConstraintLayout.LayoutParams.MATCH_PARENT));

        progressBar = mainLayout.findViewById(R.id.progressBar2);
        handler.postDelayed(safetyHide, SAFETY_TIMEOUT_MS);
    }

    /** Скрыть экран загрузки (вызывается из нативного клиента через JNI). */
    public void hide() {
        handler.removeCallbacks(safetyHide);
        if (mainLayout == null || mainLayout.getVisibility() != View.VISIBLE) return;

        Animation fadeOut = AnimationUtils.loadAnimation(activity, R.anim.fade_out);
        fadeOut.setAnimationListener(new Animation.AnimationListener() {
            @Override
            public void onAnimationStart(Animation animation) { }

            @Override
            public void onAnimationEnd(Animation animation) {
                mainLayout.setVisibility(View.GONE);
            }

            @Override
            public void onAnimationRepeat(Animation animation) { }
        });
        mainLayout.startAnimation(fadeOut);
    }

    public void show() {
        handler.removeCallbacks(safetyHide);
        handler.postDelayed(safetyHide, SAFETY_TIMEOUT_MS);
        if (mainLayout != null) {
            mainLayout.setVisibility(View.VISIBLE);
            if (progressBar != null) progressBar.setIndeterminate(true);
        }
    }

    public void destroy() {
        handler.removeCallbacks(safetyHide);
        if (mainLayout != null) {
            mainLayout.clearAnimation();
            mainLayout.setVisibility(View.GONE);
        }
    }
}
