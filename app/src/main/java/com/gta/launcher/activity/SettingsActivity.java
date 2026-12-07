package com.gta.launcher.activity;

import android.app.Dialog;
import android.content.ClipData;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.ImageView;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.Toast;

import androidx.appcompat.app.AppCompatActivity;
import androidx.core.content.FileProvider;

import com.gta.game.R;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.io.PrintWriter;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Enumeration;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.function.IntConsumer;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * Настройки лончера в стиле SAMP Unity.
 * «Проверить файлы» работает: отчёт по манифесту + докачка недостающего или
 * ссылка на архив с сайта. Остальные пункты пока только вид.
 */
public class SettingsActivity extends AppCompatActivity {

    /** Архив кеша лежит рядом с манифестом: .../cache.zip */
    private static final String ARCHIVE_URL =
            MainActivity.DISTRIBUTION_URL.replace("distribution.json", "cache.zip");
    private static final String ZIP_PATH = MainActivity.GAME_DIR + "/.cache_install.zip";

    /** Бот @BotFather, добавленный админом в канал. Пусто — шлём через «Поделиться». */
    private static final String TELEGRAM_BOT_TOKEN = "";
    private static final String TELEGRAM_CHAT_ID = "@samp_android_app";

    /** Идёт скачивание/распаковка архива — «Очистить кэш» в это время запрещён. */
    private volatile boolean archiveBusy = false;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        try {
            setFullScreenMode();
            setContentView(R.layout.settings_activity);

            findViewById(R.id.backButton).setOnClickListener(v -> finish());
            findViewById(R.id.navHome).setOnClickListener(v -> finish());
            findViewById(R.id.navPlay).setOnClickListener(v -> finish());
            // navSettings — уже на этом экране.
            findViewById(R.id.rowCheckFiles).setOnClickListener(v -> showCheckDialog());
            findViewById(R.id.rowClearCache).setOnClickListener(v -> showClearCacheDialog());
            findViewById(R.id.rowSendLog).setOnClickListener(v -> sendLog());
            findViewById(R.id.rowKeyboard).setOnClickListener(v -> showKeyboardDialog());
        } catch (Exception e) {
            Log.e("SettingsActivity", "onCreate: " + e.getMessage(), e);
            finish();
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        refreshCacheSize();
        updateKeyboardDesc();
    }

    // ==================== Клавиатура ====================

    private static final String SETTINGS_INI = MainActivity.GAME_DIR + "/SAMP/settings.ini";

    private void showKeyboardDialog() {
        final Dialog dialog = new Dialog(this);
        dialog.setContentView(R.layout.dialog_keyboard);

        final ImageView noneCheck = dialog.findViewById(R.id.kbNoneCheck);
        final ImageView uaCheck = dialog.findViewById(R.id.kbUaCheck);
        final ImageView ptCheck = dialog.findViewById(R.id.kbPtCheck);
        final ImageView ruCheck = dialog.findViewById(R.id.kbRuCheck);
        final ImageView arCheck = dialog.findViewById(R.id.kbArCheck);
        final ImageView faCheck = dialog.findViewById(R.id.kbFaCheck);

        String current = getKeyboardLang();
        noneCheck.setVisibility("none".equals(current) ? View.VISIBLE : View.INVISIBLE);
        uaCheck.setVisibility("ua".equals(current) ? View.VISIBLE : View.INVISIBLE);
        ptCheck.setVisibility("pt".equals(current) ? View.VISIBLE : View.INVISIBLE);
        ruCheck.setVisibility("ru".equals(current) ? View.VISIBLE : View.INVISIBLE);
        arCheck.setVisibility("ar".equals(current) ? View.VISIBLE : View.INVISIBLE);
        faCheck.setVisibility("fa".equals(current) ? View.VISIBLE : View.INVISIBLE);

        dialog.findViewById(R.id.kbNone).setOnClickListener(v -> chooseKeyboard("none", dialog));
        dialog.findViewById(R.id.kbUa).setOnClickListener(v -> chooseKeyboard("ua", dialog));
        dialog.findViewById(R.id.kbPt).setOnClickListener(v -> chooseKeyboard("pt", dialog));
        dialog.findViewById(R.id.kbRu).setOnClickListener(v -> chooseKeyboard("ru", dialog));
        dialog.findViewById(R.id.kbAr).setOnClickListener(v -> chooseKeyboard("ar", dialog));
        dialog.findViewById(R.id.kbFa).setOnClickListener(v -> chooseKeyboard("fa", dialog));
        dialog.findViewById(R.id.kbCancel).setOnClickListener(v -> dialog.dismiss());

        showBottomSheet(dialog);
    }

    private void chooseKeyboard(String value, Dialog dialog) {
        if (writeIniValue("gui", "keyboardlang", value)) {
            Toast.makeText(this, R.string.keyboard_saved, Toast.LENGTH_SHORT).show();
            updateKeyboardDesc();
        }
        dialog.dismiss();
    }

    private void updateKeyboardDesc() {
        TextView desc = findViewById(R.id.keyboardDesc);
        if (desc == null) return;
        String lang = getKeyboardLang();
        int res = "ua".equals(lang) ? R.string.keyboard_ukrainian
                : "pt".equals(lang) ? R.string.keyboard_portuguese
                : "ru".equals(lang) ? R.string.keyboard_russian
                : "ar".equals(lang) ? R.string.keyboard_arabic
                : "fa".equals(lang) ? R.string.keyboard_persian
                : R.string.keyboard_english;
        desc.setText(res);
    }

    private String getKeyboardLang() {
        String v = readIniValue("gui", "keyboardlang");
        return (v == null || v.isEmpty()) ? "none" : v.toLowerCase();
    }

    private String readIniValue(String section, String key) {
        File f = new File(SETTINGS_INI);
        boolean inSection = false;
        try (BufferedReader r = new BufferedReader(
                new InputStreamReader(new FileInputStream(f), "UTF-8"))) {
            String line;
            while ((line = r.readLine()) != null) {
                String t = line.trim();
                if (t.startsWith("[")) {
                    inSection = t.equalsIgnoreCase("[" + section + "]");
                    continue;
                }
                if (!inSection) continue;
                if (t.toLowerCase().startsWith(key + "=")) {
                    String v = t.substring(key.length() + 1).trim();
                    if (!v.isEmpty()) return v;
                }
            }
        } catch (Exception ignored) {
        }
        return null;
    }

    private boolean writeIniValue(String section, String key, String value) {
        File f = new File(SETTINGS_INI);
        List<String> out = new ArrayList<>();
        boolean inSection = false, keySet = false;
        int sectionIdx = -1;
        try {
            if (f.exists()) {
                try (BufferedReader r = new BufferedReader(
                        new InputStreamReader(new FileInputStream(f), "UTF-8"))) {
                    String line;
                    while ((line = r.readLine()) != null) {
                        String t = line.trim();
                        if (t.startsWith("[")) {
                            inSection = t.equalsIgnoreCase("[" + section + "]");
                            if (inSection) sectionIdx = out.size();
                            out.add(line);
                            continue;
                        }
                        if (inSection && t.toLowerCase().startsWith(key + "=")) {
                            out.add(key + "=" + value);
                            keySet = true;
                            continue;
                        }
                        out.add(line);
                    }
                }
            }
            if (sectionIdx < 0) {
                out.add("[" + section + "]");
                sectionIdx = out.size() - 1;
            }
            if (!keySet) out.add(Math.min(sectionIdx + 1, out.size()), key + "=" + value);
            try (PrintWriter w = new PrintWriter(
                    new OutputStreamWriter(new FileOutputStream(f), "UTF-8"))) {
                for (String l : out) w.println(l);
            }
            return true;
        } catch (Exception e) {
            Log.e("SettingsActivity", "writeIniValue: " + e.getMessage(), e);
            return false;
        }
    }

    // ==================== Отправить лог ====================

    /** Отдать лог игры в Telegram (или любой мессенджер через «Поделиться»). */
    private void sendLog() {
        new Thread(() -> {
            try {
                File log = new File(MainActivity.GAME_DIR, "logcat.txt");
                if (!log.isFile() || log.length() == 0) {
                    runOnUiThread(() -> Toast.makeText(this, R.string.log_missing,
                            Toast.LENGTH_SHORT).show());
                    return;
                }
                File toSend = log;
                if (log.length() > 20L * 1024 * 1024) {
                    // огромный лог — шлём последние 5 МБ
                    toSend = new File(getCacheDir(), "logcat_tail.txt");
                    copyTail(log, toSend, 5L * 1024 * 1024);
                }

                if (!TELEGRAM_BOT_TOKEN.isEmpty() && sendToTelegram(toSend)) {
                    runOnUiThread(() -> Toast.makeText(this, R.string.log_sent,
                            Toast.LENGTH_SHORT).show());
                    return;
                }

                Uri uri = FileProvider.getUriForFile(this,
                        getPackageName() + ".provider", toSend);
                Intent send = new Intent(Intent.ACTION_SEND);
                send.setType("text/plain");
                send.putExtra(Intent.EXTRA_STREAM, uri);
                send.putExtra(Intent.EXTRA_SUBJECT, "SA:MP Mobile log");
                send.putExtra(Intent.EXTRA_TEXT,
                        getString(R.string.log_share_text, android.os.Build.MODEL));
                send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                send.setClipData(ClipData.newRawUri("log", uri));

                runOnUiThread(() -> {
                    try {
                        // сразу Telegram, без выбора приложений; если его нет — системный выбор
                        Intent telegram = new Intent(send);
                        telegram.setPackage("org.telegram.messenger");
                        if (telegram.resolveActivity(getPackageManager()) != null) {
                            startActivity(telegram);
                        } else {
                            startActivity(Intent.createChooser(send,
                                    getString(R.string.log_send_chooser)));
                        }
                    } catch (Exception e) {
                        Log.e("SettingsActivity", "sendLog ui: " + e.getMessage());
                        Toast.makeText(this, R.string.log_error, Toast.LENGTH_SHORT).show();
                    }
                });
            } catch (Exception e) {
                Log.e("SettingsActivity", "sendLog: " + e.getMessage(), e);
                runOnUiThread(() -> Toast.makeText(this, R.string.log_error,
                        Toast.LENGTH_SHORT).show());
            }
        }).start();
    }

    /** Отправка файла ботом в канал (sendDocument). true — принят Telegram. */
    private boolean sendToTelegram(File file) {
        String boundary = "----SampMobile" + System.currentTimeMillis();
        HttpURLConnection c = null;
        try {
            c = (HttpURLConnection) new URL(
                    "https://api.telegram.org/bot" + TELEGRAM_BOT_TOKEN + "/sendDocument")
                    .openConnection();
            c.setConnectTimeout(15000);
            c.setReadTimeout(120000);
            c.setDoOutput(true);
            c.setRequestMethod("POST");
            c.setRequestProperty("Content-Type", "multipart/form-data; boundary=" + boundary);

            try (java.io.OutputStream out = new BufferedOutputStream(c.getOutputStream())) {
                writeField(out, boundary, "chat_id", TELEGRAM_CHAT_ID);
                writeField(out, boundary, "caption",
                        getString(R.string.log_share_text, android.os.Build.MODEL));

                out.write(("--" + boundary + "\r\n").getBytes("UTF-8"));
                out.write(("Content-Disposition: form-data; name=\"document\"; filename=\""
                        + file.getName() + "\"\r\n").getBytes("UTF-8"));
                out.write("Content-Type: application/octet-stream\r\n\r\n".getBytes("UTF-8"));
                try (FileInputStream in = new FileInputStream(file)) {
                    byte[] buf = new byte[64 * 1024];
                    int n;
                    while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
                }
                out.write("\r\n".getBytes("UTF-8"));
                out.write(("--" + boundary + "--\r\n").getBytes("UTF-8"));
            }

            int code = c.getResponseCode();
            return code == 200;
        } catch (Exception e) {
            Log.e("SettingsActivity", "sendToTelegram: " + e.getMessage(), e);
            return false;
        } finally {
            if (c != null) c.disconnect();
        }
    }

    private void writeField(java.io.OutputStream out, String boundary, String name, String value)
            throws Exception {
        out.write(("--" + boundary + "\r\n").getBytes("UTF-8"));
        out.write(("Content-Disposition: form-data; name=\"" + name + "\"\r\n\r\n").getBytes("UTF-8"));
        out.write((value + "\r\n").getBytes("UTF-8"));
    }

    private void copyTail(File src, File dst, long tailBytes) throws Exception {
        long start = Math.max(0, src.length() - tailBytes);
        try (FileInputStream in = new FileInputStream(src);
             FileOutputStream out = new FileOutputStream(dst)) {
            long skipped = 0;
            while (skipped < start) {
                long s = in.skip(start - skipped);
                if (s <= 0) break;
                skipped += s;
            }
            byte[] buf = new byte[64 * 1024];
            int n;
            while ((n = in.read(buf)) > 0) {
                out.write(buf, 0, n);
            }
        }
    }

    // ==================== Очистка кэша ====================

    /** Показать под строкой «Очистить кэш», сколько занимают временные файлы. */
    private void refreshCacheSize() {
        final TextView desc = findViewById(R.id.clearCacheDesc);
        new Thread(() -> {
            final long bytes = computeTempBytes();
            runOnUiThread(() -> {
                if (desc == null) return;
                desc.setText(bytes > 0
                        ? getString(R.string.clear_cache_desc_size, formatSize(bytes))
                        : getString(R.string.clear_cache_desc_empty));
            });
        }).start();
    }

    private void showClearCacheDialog() {
        if (archiveBusy) {
            Toast.makeText(this, R.string.clear_cache_busy, Toast.LENGTH_SHORT).show();
            return;
        }
        final Dialog dialog = new Dialog(this);
        dialog.setContentView(R.layout.dialog_clear_cache);

        final TextView status = dialog.findViewById(R.id.clearCacheStatus);
        final Button clearBtn = dialog.findViewById(R.id.clearCacheDo);
        final Button cancelBtn = dialog.findViewById(R.id.clearCacheCancel);

        cancelBtn.setOnClickListener(v -> dialog.dismiss());
        clearBtn.setOnClickListener(v -> new Thread(() -> {
            final long freed = clearTempFiles();
            runOnUiThread(() -> {
                Toast.makeText(this,
                        getString(R.string.clear_cache_done, formatSize(freed)),
                        Toast.LENGTH_SHORT).show();
                dialog.dismiss();
                refreshCacheSize();
            });
        }).start());

        status.setText(getString(R.string.clear_cache_status, "…"));
        showBottomSheet(dialog);

        new Thread(() -> {
            final long bytes = computeTempBytes();
            runOnUiThread(() -> {
                if (!dialog.isShowing()) return;
                if (bytes == 0) {
                    status.setText(R.string.clear_cache_nothing);
                    clearBtn.setEnabled(false);
                } else {
                    status.setText(getString(R.string.clear_cache_status, formatSize(bytes)));
                }
            });
        }).start();
    }

    /** Временное: архив установки, недокачанные .part и кэш приложения. */
    private long computeTempBytes() {
        long total = 0;
        try {
            File archive = new File(MainActivity.GAME_DIR, ".cache_install.zip");
            if (archive.isFile()) total += archive.length();
            total += sumBySuffix(new File(MainActivity.GAME_DIR), ".part");
            total += dirSize(getCacheDir());
        } catch (Exception e) {
            Log.e("SettingsActivity", "computeTempBytes: " + e.getMessage());
        }
        return total;
    }

    private long clearTempFiles() {
        long freed = 0;
        try {
            File archive = new File(MainActivity.GAME_DIR, ".cache_install.zip");
            if (archive.isFile()) {
                freed += archive.length();
                //noinspection ResultOfMethodCallIgnored
                archive.delete();
            }
            freed += deleteBySuffix(new File(MainActivity.GAME_DIR), ".part");
            freed += deleteDirContents(getCacheDir());
        } catch (Exception e) {
            Log.e("SettingsActivity", "clearTempFiles: " + e.getMessage());
        }
        return freed;
    }

    private long sumBySuffix(File dir, String suffix) {
        long total = 0;
        File[] kids = dir.listFiles();
        if (kids == null) return 0;
        for (File f : kids) {
            if (f.isDirectory()) {
                total += sumBySuffix(f, suffix);
            } else if (f.getName().endsWith(suffix)) {
                total += f.length();
            }
        }
        return total;
    }

    private long deleteBySuffix(File dir, String suffix) {
        long total = 0;
        File[] kids = dir.listFiles();
        if (kids == null) return 0;
        for (File f : kids) {
            if (f.isDirectory()) {
                total += deleteBySuffix(f, suffix);
            } else if (f.getName().endsWith(suffix)) {
                total += f.length();
                //noinspection ResultOfMethodCallIgnored
                f.delete();
            }
        }
        return total;
    }

    private long dirSize(File dir) {
        if (dir == null) return 0;
        long total = 0;
        File[] kids = dir.listFiles();
        if (kids == null) return 0;
        for (File f : kids) {
            if (f.isDirectory()) total += dirSize(f);
            else total += f.length();
        }
        return total;
    }

    private long deleteDirContents(File dir) {
        if (dir == null) return 0;
        long total = 0;
        File[] kids = dir.listFiles();
        if (kids == null) return 0;
        for (File f : kids) {
            if (f.isDirectory()) {
                total += deleteDirContents(f);
                //noinspection ResultOfMethodCallIgnored
                f.delete();
            } else {
                total += f.length();
                //noinspection ResultOfMethodCallIgnored
                f.delete();
            }
        }
        return total;
    }

    private String formatSize(long bytes) {
        if (bytes < 1024) return bytes + " " + getString(R.string.unit_bytes);
        if (bytes < 1024L * 1024) return String.format(Locale.US, "%.0f", bytes / 1024.0) + " " + getString(R.string.unit_kb);
        if (bytes < 1024L * 1024 * 1024) {
            return String.format(Locale.US, "%.1f", bytes / (1024.0 * 1024.0)) + " " + getString(R.string.unit_mb);
        }
        return String.format(Locale.US, "%.2f", bytes / (1024.0 * 1024.0 * 1024.0)) + " " + getString(R.string.unit_gb);
    }

    // ==================== Проверка файлов ====================

    private void showCheckDialog() {
        final Dialog dialog = new Dialog(this);
        dialog.setContentView(R.layout.dialog_check_files);

        final TextView status = dialog.findViewById(R.id.checkStatus);
        final ProgressBar bar = dialog.findViewById(R.id.checkProgress);
        final Button downloadBtn = dialog.findViewById(R.id.checkDownload);
        final Button closeBtn = dialog.findViewById(R.id.checkClose);

        closeBtn.setOnClickListener(v -> dialog.dismiss());

        status.setText(R.string.check_in_progress);
        bar.setVisibility(View.GONE);
        downloadBtn.setVisibility(View.GONE);

        showBottomSheet(dialog);

        new Thread(() -> {
            int count = 0;
            long mb = 0;
            long bytesMissing = 0;
            GameDownloader.Manifest manifest = null;
            List<GameDownloader.CacheFile> need = null;
            boolean serverDown = false;
            try {
                String json = GameDownloader.httpGet(MainActivity.DISTRIBUTION_URL);
                manifest = GameDownloader.parseManifest(json);
                need = GameDownloader.missingFiles(manifest, MainActivity.GAME_DIR, detectGpuVariant());
                long bytes = 0;
                for (GameDownloader.CacheFile f : need) bytes += f.bytes;
                bytesMissing = bytes;
                count = need.size();
                mb = bytes / (1024 * 1024);
            } catch (Exception e) {
                Log.e("SettingsActivity", "checkFiles: " + e.getMessage(), e);
                serverDown = true;
            }

            final int filesCount = count;
            final long totalMb = mb;
            final long missingBytes = bytesMissing;
            final boolean down = serverDown;
            final GameDownloader.Manifest m = manifest;
            final List<GameDownloader.CacheFile> missing = need;

            runOnUiThread(() -> {
                if (!dialog.isShowing()) return;
                if (down) {
                    status.setText(R.string.check_server_down);
                    downloadBtn.setVisibility(View.GONE);
                } else if (filesCount == 0) {
                    status.setText(R.string.check_all_ok);
                    downloadBtn.setVisibility(View.GONE);
                } else {
                    status.setText(getString(R.string.check_missing, filesCount, totalMb));
                    downloadBtn.setVisibility(View.VISIBLE);
                    downloadBtn.setOnClickListener(v -> {
                        // немного не хватает — докачиваем точечно; почти пусто — качаем архив
                        if (missingBytes <= 100L * 1024 * 1024) {
                            startDownload(dialog, m, missing, status, bar, downloadBtn);
                        } else {
                            startArchiveInstall(dialog, status, bar, downloadBtn);
                        }
                    });
                }
            });
        }).start();
    }

    private void startDownload(final Dialog dialog, final GameDownloader.Manifest manifest,
                               final List<GameDownloader.CacheFile> need, final TextView status,
                               final ProgressBar bar, final Button downloadBtn) {
        if (manifest == null || need == null || need.isEmpty()) return;
        downloadBtn.setEnabled(false);
        bar.setProgress(0);
        bar.setVisibility(View.VISIBLE);

        new Thread(() -> {
            try {
                GameDownloader.downloadList(this, manifest.cdn, need, MainActivity.GAME_DIR,
                        new GameDownloader.Callback() {
                            @Override
                            public void onStatus(String text) {
                                runOnUiThread(() -> {
                                    if (dialog.isShowing()) status.setText(text);
                                });
                            }

                            @Override
                            public void onProgress(int percent) {
                                runOnUiThread(() -> {
                                    if (dialog.isShowing()) bar.setProgress(percent);
                                });
                            }

                            @Override
                            public void onReady() { }

                            @Override
                            public void onError(String message) {
                                runOnUiThread(() -> {
                                    if (dialog.isShowing()) status.setText(message);
                                });
                            }
                        });
                runOnUiThread(() -> {
                    if (!dialog.isShowing()) return;
                    status.setText(R.string.check_done);
                    bar.setVisibility(View.GONE);
                    downloadBtn.setVisibility(View.GONE);
                });
            } catch (Exception e) {
                Log.e("SettingsActivity", "download: " + e.getMessage(), e);
                runOnUiThread(() -> {
                    if (!dialog.isShowing()) return;
                    status.setText(getString(R.string.check_error, String.valueOf(e.getMessage())));
                    bar.setVisibility(View.GONE);
                    downloadBtn.setEnabled(true);
                });
            }
        }).start();
    }

    private void showBottomSheet(Dialog dialog) {
        dialog.show();
        Window w = dialog.getWindow();
        if (w != null) {
            w.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
            w.setLayout(WindowManager.LayoutParams.MATCH_PARENT, WindowManager.LayoutParams.WRAP_CONTENT);
            w.setGravity(Gravity.BOTTOM);
            w.addFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);
            WindowManager.LayoutParams lp = w.getAttributes();
            lp.dimAmount = 0.55f;
            w.setAttributes(lp);
        }
    }

    /** Скачать архив кеша и сразу распаковать в GTA — играть можно без ручной распаковки. */
    private void startArchiveInstall(final Dialog dialog, final TextView status,
                                     final ProgressBar bar, final Button downloadBtn) {
        downloadBtn.setVisibility(View.GONE);
        archiveBusy = true;
        bar.setProgress(0);
        bar.setVisibility(View.VISIBLE);
        status.setText(R.string.check_archive_download);

        new Thread(() -> {
            final File zip = new File(ZIP_PATH);
            try {
                downloadArchive(zip, percent -> runOnUiThread(() -> {
                    if (!dialog.isShowing()) return;
                    bar.setProgress(percent);
                    status.setText(getString(R.string.check_archive_download) + " " + percent + "%");
                }));

                runOnUiThread(() -> {
                    if (!dialog.isShowing()) return;
                    bar.setProgress(0);
                    status.setText(R.string.check_archive_unzip);
                });
                final Set<String> keepIfExists = new HashSet<>(Arrays.asList(
                        "settings.ini", "gta_sa.set", "svconfig.ini"));
                try {
                    keepIfExists.addAll(GameDownloader
                            .parseManifest(GameDownloader.httpGet(MainActivity.DISTRIBUTION_URL))
                            .continueNames);
                } catch (Exception ignored) {
                    // офлайн — остаёмся со встроенным списком
                }
                unzip(zip, percent -> runOnUiThread(() -> {
                    if (!dialog.isShowing()) return;
                    bar.setProgress(percent);
                    status.setText(getString(R.string.check_archive_unzip) + " " + percent + "%");
                }), keepIfExists);

                //noinspection ResultOfMethodCallIgnored
                zip.delete();

                archiveBusy = false;
                final int missing = countMissing();
                runOnUiThread(() -> {
                    if (!dialog.isShowing()) return;
                    bar.setVisibility(View.GONE);
                    if (missing == 0) {
                        status.setText(R.string.check_done);
                        downloadBtn.setVisibility(View.GONE);
                    } else if (missing > 0) {
                        status.setText(getString(R.string.check_missing_after_archive, missing));
                        downloadBtn.setVisibility(View.VISIBLE);
                    } else {
                        status.setText(R.string.check_server_down);
                    }
                });
            } catch (Exception e) {
                Log.e("SettingsActivity", "archive install: " + e.getMessage(), e);
                archiveBusy = false;
                final boolean zipMissing = e instanceof java.io.FileNotFoundException
                        || (e.getMessage() != null && e.getMessage().contains(".cache_install.zip"));
                runOnUiThread(() -> {
                    if (!dialog.isShowing()) return;
                    bar.setVisibility(View.GONE);
                    status.setText(zipMissing
                            ? getString(R.string.check_archive_missing)
                            : getString(R.string.check_error, String.valueOf(e.getMessage())));
                });
            }
        }).start();
    }

    private void downloadArchive(File dest, IntConsumer progress) throws Exception {
        File parent = dest.getParentFile();
        if (parent != null) parent.mkdirs();

        HttpURLConnection conn = (HttpURLConnection) new URL(ARCHIVE_URL).openConnection();
        conn.setConnectTimeout(15000);
        conn.setReadTimeout(30000);
        conn.connect();
        if (conn.getResponseCode() != HttpURLConnection.HTTP_OK) {
            throw new Exception("HTTP " + conn.getResponseCode());
        }
        long total = conn.getContentLengthLong();
        try (InputStream in = new BufferedInputStream(conn.getInputStream(), 64 * 1024);
             FileOutputStream out = new FileOutputStream(dest)) {
            byte[] buf = new byte[64 * 1024];
            long done = 0;
            long last = 0;
            int n;
            while ((n = in.read(buf)) > 0) {
                out.write(buf, 0, n);
                done += n;
                if (total > 0 && System.currentTimeMillis() - last > 200) {
                    last = System.currentTimeMillis();
                    progress.accept((int) (done * 100L / total));
                }
            }
        } finally {
            conn.disconnect();
        }
    }

    private void unzip(File zipFile, IntConsumer progress, Set<String> keepIfExists) throws Exception {
        final String base = new File(MainActivity.GAME_DIR).getCanonicalPath();
        try (ZipFile zip = new ZipFile(zipFile)) {
            int totalEntries = zip.size();
            int done = 0;
            Enumeration<? extends ZipEntry> entries = zip.entries();
            while (entries.hasMoreElements()) {
                ZipEntry entry = entries.nextElement();
                String name = normalizeEntryName(entry.getName());
                if (!entry.isDirectory() && !name.isEmpty() && !name.startsWith("__MACOSX/")) {
                    File outFile = new File(MainActivity.GAME_DIR, name);
                    String target = outFile.getCanonicalPath();
                    boolean userFile = keepIfExists.contains(outFile.getName()) && outFile.exists();
                    if (!userFile && target.startsWith(base + File.separator)) {
                        File parent = outFile.getParentFile();
                        if (parent != null) parent.mkdirs();
                        try (InputStream in = new BufferedInputStream(zip.getInputStream(entry), 64 * 1024);
                             FileOutputStream out = new FileOutputStream(outFile)) {
                            byte[] buf = new byte[64 * 1024];
                            int n;
                            while ((n = in.read(buf)) > 0) {
                                out.write(buf, 0, n);
                            }
                        }
                    }
                }
                done++;
                if (totalEntries > 0) {
                    progress.accept((int) (done * 100L / totalEntries));
                }
            }
        }
    }

    /** В архиве может быть «cache/», «distributions/cache/» или «GTA/» — срезаем. */
    private String normalizeEntryName(String raw) {
        String name = raw.replace('\\', '/');
        while (name.startsWith("./")) name = name.substring(2);
        while (name.startsWith("/")) name = name.substring(1);
        if (name.startsWith("distributions/cache/")) {
            name = name.substring("distributions/cache/".length());
        } else if (name.startsWith("cache/")) {
            name = name.substring("cache/".length());
        } else if (name.startsWith("GTA/")) {
            name = name.substring("GTA/".length());
        }
        return name;
    }

    private int countMissing() {
        try {
            String json = GameDownloader.httpGet(MainActivity.DISTRIBUTION_URL);
            GameDownloader.Manifest m = GameDownloader.parseManifest(json);
            return GameDownloader.missingFiles(m, MainActivity.GAME_DIR, detectGpuVariant()).size();
        } catch (Exception e) {
            Log.e("SettingsActivity", "countMissing: " + e.getMessage());
            return -1;
        }
    }

    /** Adreno -> dxt(A), Mali -> etc(M), остальное -> pvr(PT). */
    private String detectGpuVariant() {
        String hw = android.os.Build.HARDWARE != null
                ? android.os.Build.HARDWARE.toLowerCase() : "";
        if (hw.contains("qcom") || hw.contains("msm")) return "A";
        if (hw.contains("mt") || hw.contains("exynos") || hw.contains("kirin")
                || hw.contains("samsung")) return "M";
        return "PT";
    }

    // ==================== Каркас ====================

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
                                | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
            } catch (Exception e) {
                Log.e("SettingsActivity", "onWindowFocusChanged: " + e.getMessage());
            }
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
                            | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);

            getWindow().setFlags(
                    WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
                    WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS);

            getWindow().setStatusBarColor(Color.TRANSPARENT);
            getWindow().setNavigationBarColor(Color.TRANSPARENT);

            if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.P) {
                WindowManager.LayoutParams params = getWindow().getAttributes();
                params.layoutInDisplayCutoutMode =
                        WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
                getWindow().setAttributes(params);
            }

            if (getSupportActionBar() != null) {
                getSupportActionBar().hide();
            }
        } catch (Exception e) {
            Log.e("SettingsActivity", "setFullScreenMode: " + e.getMessage());
        }
    }
}
