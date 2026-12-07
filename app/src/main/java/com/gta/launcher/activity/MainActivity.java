package com.gta.launcher.activity;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.util.Log;
import android.view.View;
import android.view.WindowManager;
import android.view.inputmethod.InputMethodManager;
import android.widget.Button;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.Toast;

import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.appcompat.app.AppCompatActivity;
import androidx.core.content.ContextCompat;

import com.gta.game.R;
import com.gta.game.SAMP;
import com.gta.launcher.net.ServerQuery;

public class MainActivity extends AppCompatActivity {
    private Handler handler = new Handler(Looper.getMainLooper());
    private Button startButton;
    private TextView title1, title2, cacheText, downloadText;
    private TextView siteText, serverName, serverIp, serverStats;
    private View navHome, navPlay, navSettings, telegramButton;
    private ProgressBar downloadProgress;
    private boolean storagePermissionGranted = false;

    // ---- система загрузки кеша (Kyiv Mobile RP) ----
    static final String DISTRIBUTION_URL = "https://dl.samp.mobi/gta2.11/distribution.json";
    static final String GAME_DIR = "/storage/emulated/0/GTA";
    private volatile boolean cacheReady = false;
    private volatile boolean downloading = false;
    private GameDownloader.Manifest manifest;
    private String gpuVariant;

    private final ActivityResultLauncher<String[]> requestStoragePermissionLauncher =
            registerForActivityResult(new ActivityResultContracts.RequestMultiplePermissions(), permissions -> {
                boolean allGranted = true;
                for (Boolean granted : permissions.values()) {
                    if (!granted) {
                        allGranted = false;
                        break;
                    }
                }

                if (allGranted) {
                    storagePermissionGranted = true;
                    Log.d("MainActivity", "All storage permissions granted");
                    startGameIfReady();
                } else {
                    storagePermissionGranted = false;
                    Log.e("MainActivity", "Storage permissions denied");
                    Toast.makeText(this, getString(R.string.perm_storage_required), Toast.LENGTH_LONG).show();

                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                        requestManageStoragePermission();
                    }
                }
            });

    /** true — после выбора сервера сразу проверить кеш и запустить игру. */
    private boolean autoStartAfterCache = false;

    private final ActivityResultLauncher<Intent> serversLauncher =
            registerForActivityResult(new ActivityResultContracts.StartActivityForResult(), result -> {
                if (result.getResultCode() == RESULT_OK) {
                    autoStartAfterCache = true;
                    if (storagePermissionGranted) {
                        checkCache();
                    } else {
                        checkAndRequestStoragePermission();
                    }
                }
            });

    private final ActivityResultLauncher<Intent> manageStorageLauncher =
            registerForActivityResult(new ActivityResultContracts.StartActivityForResult(), result -> {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                    if (Environment.isExternalStorageManager()) {
                        storagePermissionGranted = true;
                        Log.d("MainActivity", "Manage storage permission granted");
                        startGameIfReady();
                    } else {
                        storagePermissionGranted = false;
                        Log.e("MainActivity", "Manage storage permission denied");
                        Toast.makeText(this, getString(R.string.perm_storage_full), Toast.LENGTH_LONG).show();
                    }
                }
            });

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        Log.d("MainActivity", "onCreate started");

        try {
            setFullScreenMode();
            setContentView(R.layout.main_activity);

            Log.d("MainActivity", "ContentView set");

            initViews();
            setupClickListeners();
            loadServerInfo();

            checkAndRequestStoragePermission();

            Log.d("MainActivity", "onCreate completed successfully");

        } catch (Exception e) {
            Log.e("MainActivity", "Critical error in onCreate: " + e.getMessage(), e);
            finish();
        }
    }

    private void checkAndRequestStoragePermission() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            if (Environment.isExternalStorageManager()) {
                storagePermissionGranted = true;
                Log.d("MainActivity", "Already have manage storage permission");
            } else {
                requestManageStoragePermission();
            }
        } else if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
            String[] permissions;
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                permissions = new String[]{
                        android.Manifest.permission.READ_MEDIA_IMAGES,
                        android.Manifest.permission.READ_MEDIA_VIDEO,
                        android.Manifest.permission.READ_MEDIA_AUDIO
                };
            } else {
                permissions = new String[]{
                        android.Manifest.permission.READ_EXTERNAL_STORAGE,
                        android.Manifest.permission.WRITE_EXTERNAL_STORAGE
                };
            }

            boolean allGranted = true;
            for (String perm : permissions) {
                if (ContextCompat.checkSelfPermission(this, perm) != PackageManager.PERMISSION_GRANTED) {
                    allGranted = false;
                    break;
                }
            }

            if (allGranted) {
                storagePermissionGranted = true;
                Log.d("MainActivity", "Already have storage permissions");
            } else {
                requestStoragePermissionLauncher.launch(permissions);
            }
        } else {
            storagePermissionGranted = true;
        }
    }

    private void requestManageStoragePermission() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            try {
                Intent intent = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION);
                intent.setData(Uri.parse("package:" + getPackageName()));
                manageStorageLauncher.launch(intent);
            } catch (Exception e) {
                Intent intent = new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION);
                manageStorageLauncher.launch(intent);
            }
        }
    }

    private void startGameIfReady() {
        if (storagePermissionGranted) {
            checkCache();
        } else {
            Toast.makeText(this, getString(R.string.perm_storage_denied), Toast.LENGTH_LONG).show();
        }
    }

    private void setFullScreenMode() {
        try {
            getWindow().getDecorView().setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_FULLSCREEN
                            | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
            );

            getWindow().setFlags(
                    WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
                    WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS
            );

            getWindow().setStatusBarColor(android.graphics.Color.TRANSPARENT);
            getWindow().setNavigationBarColor(android.graphics.Color.TRANSPARENT);

            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                WindowManager.LayoutParams params = getWindow().getAttributes();
                params.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
                getWindow().setAttributes(params);
            }

            if (getSupportActionBar() != null) {
                getSupportActionBar().hide();
            }
        } catch (Exception e) {
            Log.e("MainActivity", "Error in setFullScreenMode: " + e.getMessage());
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        // после выбора сервера обновляем карточку на главном экране
        loadServerInfo();
        // после скачивания/распаковки в настройках обновляем статус файлов
        if (storagePermissionGranted && !downloading) {
            checkCache();
        }
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            try {
                getWindow().getDecorView().setSystemUiVisibility(
                        View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                                | View.SYSTEM_UI_FLAG_FULLSCREEN
                                | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                );
            } catch (Exception e) {
                Log.e("MainActivity", "Error in onWindowFocusChanged: " + e.getMessage());
            }
        }
    }

    private void initViews() {
        try {
            title1 = findViewById(R.id.title1);
            title2 = findViewById(R.id.title2);
            startButton = findViewById(R.id.startButton);
            downloadText = findViewById(R.id.downloadText);
            downloadProgress = findViewById(R.id.downloadProgress);
            siteText = findViewById(R.id.siteText);
            serverName = findViewById(R.id.serverName);
            serverIp = findViewById(R.id.serverIp);
            serverStats = findViewById(R.id.serverStats);
            navHome = findViewById(R.id.navHome);
            navPlay = findViewById(R.id.navPlay);
            navSettings = findViewById(R.id.navSettings);
            telegramButton = findViewById(R.id.telegramButton);

        } catch (Exception e) {
            Log.e("MainActivity", "Error in initViews: " + e.getMessage());
        }
    }

    // ==================== система загрузки кеша ====================

    /** Adreno -> dxt(A), Mali -> etc(M), остальное -> pvr(PT) */
    private String detectGpuVariant() {
        String hw = Build.HARDWARE != null ? Build.HARDWARE.toLowerCase() : "";
        if (hw.contains("qcom") || hw.contains("msm")) return "A";
        if (hw.contains("mt") || hw.contains("exynos") || hw.contains("kirin") || hw.contains("samsung")) return "M";
        return "PT";
    }

    private void setDownloadText(String s) {
        if (downloadText != null) {
            downloadText.setVisibility(View.VISIBLE);
            downloadText.setText(s);
        }
    }

    /** Проверить кеш: тянем distribution.json, считаем недостающие файлы */
    private void checkCache() {
        gpuVariant = detectGpuVariant();
        Log.d("MainActivity", "checkCache: gpu=" + gpuVariant);
        startButton.setEnabled(false);
        setDownloadText(getString(R.string.main_checking_files));
        new Thread(() -> {
            try {
                String json = GameDownloader.httpGet(DISTRIBUTION_URL);
                GameDownloader.Manifest m = GameDownloader.parseManifest(json);
                java.util.List<GameDownloader.CacheFile> need =
                        GameDownloader.missingFiles(m, GAME_DIR, gpuVariant);
                long needBytes = 0;
                for (GameDownloader.CacheFile f : need) needBytes += f.bytes;
                final int count = need.size();
                final long mb = needBytes / (1024 * 1024);
                runOnUiThread(() -> {
                    manifest = m;
                    if (count == 0) {
                        cacheReady = true;
                        setDownloadText(getString(R.string.main_files_ok));
                        startButton.setEnabled(true);
                    } else {
                        setDownloadText(getString(R.string.main_files_missing, count, mb));
                        startButton.setEnabled(true);
                    }
                    if (autoStartAfterCache) {
                        autoStartAfterCache = false;
                        if (cacheReady) {
                            startGame();
                        } else {
                            startDownload();
                        }
                    }
                });
            } catch (Exception e) {
                Log.e("MainActivity", "checkCache failed", e);
                runOnUiThread(() -> {
                    // сервер недоступен — играем с тем, что уже скачано
                    cacheReady = true;
                    setDownloadText(getString(R.string.main_update_unavailable));
                    startButton.setEnabled(true);
                    if (autoStartAfterCache) {
                        autoStartAfterCache = false;
                        startGame();
                    }
                });
            }
        }).start();
    }

    /** Скачать недостающие файлы и запустить игру */
    private void startDownload() {
        if (downloading) return;
        if (gpuVariant == null) gpuVariant = detectGpuVariant();
        Log.d("MainActivity", "startDownload: gpu=" + gpuVariant);
        downloading = true;
        startButton.setEnabled(false);
        startButton.setText(R.string.main_downloading);
        if (downloadProgress != null) downloadProgress.setVisibility(View.VISIBLE);
        setDownloadText(getString(R.string.main_preparing));
        new Thread(() -> {
            try {
                GameDownloader.Manifest m = manifest;
                if (m == null) {
                    m = GameDownloader.parseManifest(GameDownloader.httpGet(DISTRIBUTION_URL));
                }
                java.util.List<GameDownloader.CacheFile> need =
                        GameDownloader.missingFiles(m, GAME_DIR, gpuVariant);
                GameDownloader.downloadList(MainActivity.this, m.cdn, need, GAME_DIR, new GameDownloader.Callback() {
                    @Override public void onStatus(String text) {
                        runOnUiThread(() -> setDownloadText(text));
                    }
                    @Override public void onProgress(int percent) {
                        runOnUiThread(() -> {
                            if (downloadProgress != null) downloadProgress.setProgress(percent);
                        });
                    }
                    @Override public void onReady() { }
                    @Override public void onError(String message) {
                        runOnUiThread(() -> setDownloadText(message));
                    }
                });
                runOnUiThread(() -> {
                    downloading = false;
                    cacheReady = true;
                    startButton.setText(getString(R.string.play_bth));
                    startButton.setEnabled(true);
                    if (downloadProgress != null) downloadProgress.setVisibility(View.GONE);
                    startGame();
                });
            } catch (Exception e) {
                Log.e("MainActivity", "startDownload failed", e);
                runOnUiThread(() -> {
                    downloading = false;
                    startButton.setText(getString(R.string.play_bth));
                    startButton.setEnabled(true);
                    setDownloadText(getString(R.string.main_download_error, e.getMessage()));
                });
            }
        }).start();
    }

    private void startGame() {
        try {
            if (!cacheReady) {
                startDownload();
                return;
            }
            Log.d("MainActivity", "Starting game");
            Intent gameIntent = new Intent(MainActivity.this, SAMP.class);
            startActivity(gameIntent);
        } catch (Exception e) {
            Log.e("MainActivity", "Error starting game: " + e.getMessage());
        }
    }

    private void setupClickListeners() {
        try {
            startButton.setOnClickListener(this::handlePlay);
            if (navPlay != null) navPlay.setOnClickListener(this::handlePlay);
            if (navHome != null) navHome.setOnClickListener(v -> refreshCache());
            if (navSettings != null) navSettings.setOnClickListener(v ->
                    startActivity(new Intent(MainActivity.this, SettingsActivity.class)));
            if (siteText != null) siteText.setOnClickListener(v -> openUrl("https://samp.mobi"));
            if (telegramButton != null) telegramButton.setOnClickListener(v ->
                    openUrl("https://t.me/samp_android_app"));
        } catch (Exception e) {
            Log.e("MainActivity", "Error setting up click listeners: " + e.getMessage());
        }
    }

    /** Нажатие «Играть» — и в карточке, и большая кнопка в нижней панели: экран серверов. */
    private void handlePlay(View v) {
        try {
            v.animate().scaleX(0.9f).scaleY(0.9f).setDuration(100)
                    .withEndAction(() -> v.animate().scaleX(1f).scaleY(1f).setDuration(100).start())
                    .start();

            if (storagePermissionGranted) {
                serversLauncher.launch(new Intent(MainActivity.this, ServersActivity.class));
            } else {
                checkAndRequestStoragePermission();
            }
        } catch (Exception e) {
            Log.e("MainActivity", "Error in play click: " + e.getMessage());
        }
    }

    /** Кнопка «домой» в нижней панели — перепроверить файлы игры. */
    private void refreshCache() {
        if (storagePermissionGranted) {
            checkCache();
        } else {
            checkAndRequestStoragePermission();
        }
    }

    private void openAppSettings() {
        try {
            startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                    Uri.parse("package:" + getPackageName())));
        } catch (Exception e) {
            Log.e("MainActivity", "Error opening app settings: " + e.getMessage());
        }
    }

    private void openUrl(String url) {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
        } catch (Exception e) {
            Log.e("MainActivity", "Error opening url " + url + ": " + e.getMessage());
        }
    }

    /** Карточка сервера: берём host/port из GTA/SAMP/settings.ini. */
    private void loadServerInfo() {
        new Thread(() -> {
            String host = null;
            String port = "7777";
            java.io.File ini = new java.io.File(GAME_DIR + "/SAMP/settings.ini");
            try (java.io.BufferedReader r = new java.io.BufferedReader(
                    new java.io.InputStreamReader(new java.io.FileInputStream(ini)))) {
                String line;
                boolean inClient = false;
                while ((line = r.readLine()) != null) {
                    line = line.trim();
                    if (line.startsWith("[")) {
                        inClient = line.equalsIgnoreCase("[client]");
                        continue;
                    }
                    if (!inClient) continue;
                    int eq = line.indexOf('=');
                    if (eq <= 0) continue;
                    String key = line.substring(0, eq).trim();
                    String val = line.substring(eq + 1).trim();
                    if (key.equalsIgnoreCase("host") && !val.isEmpty()) {
                        host = val;
                    } else if (key.equalsIgnoreCase("port") && !val.isEmpty()) {
                        port = val;
                    }
                }
            } catch (Exception e) {
                Log.e("MainActivity", "loadServerInfo: " + e.getMessage());
            }
            final String h = host;
            final String p = port;
            final int portNum;
            try {
                portNum = Integer.parseInt(p);
            } catch (Exception ex) {
                return;
            }
            final ServerQuery.Result r = h != null ? ServerQuery.query(h, portNum, 1500) : null;

            runOnUiThread(() -> {
                if (serverName != null) {
                    String name = h;
                    if (r != null && r.hostname != null && !r.hostname.isEmpty()) name = r.hostname;
                    serverName.setText(name != null ? name : getString(R.string.launcher_server_unknown));
                }
                if (serverIp != null) {
                    serverIp.setText(h != null ? h + ":" + p : getString(R.string.launcher_ip_unknown));
                }
                if (serverStats != null) {
                    if (r != null && r.maxPlayers > 0) {
                        serverStats.setText(getString(R.string.server_online_fmt,
                                r.players, r.maxPlayers, r.pingMs));
                    } else {
                        serverStats.setText(R.string.launcher_players_unknown);
                    }
                }
            });
        }).start();
    }

    public static void hideKeyboard(Activity activity) {
        try {
            InputMethodManager inputManager = (InputMethodManager) activity
                    .getSystemService(Context.INPUT_METHOD_SERVICE);

            View currentFocusedView = activity.getCurrentFocus();
            if (currentFocusedView != null) {
                inputManager.hideSoftInputFromWindow(currentFocusedView.getWindowToken(), InputMethodManager.HIDE_NOT_ALWAYS);
            }
        } catch (Exception e) {
            Log.e("MainActivity", "Error hiding keyboard: " + e.getMessage());
        }
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        try {
            handler.removeCallbacksAndMessages(null);
        } catch (Exception e) {
            Log.e("MainActivity", "Error in onDestroy: " + e.getMessage());
        }
    }
}