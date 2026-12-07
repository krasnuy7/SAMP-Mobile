package com.gta.launcher.activity;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import com.gta.game.R;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * Система загрузки игрового кеша: distribution.json -> сверка файлов по размеру ->
 * докачка недостающих в /storage/emulated/0/GTA/ (патчи = поменял файл на сервере,
 * поменялся размер -> клиент сам докачает).
 */
public class GameDownloader {

    private static final String TAG = "GameDownloader";

    public interface Callback {
        /** Статусная строка для пользователя */
        void onStatus(String text);

        /** Общий прогресс 0..100 */
        void onProgress(int percent);

        /** Кеш полный — можно играть */
        void onReady();

        /** Ошибка сети/сервера (играть можно только с уже скачанными файлами) */
        void onError(String message);
    }

    public static class CacheFile {
        public String name;
        public String path;
        public long bytes;
        public String gpu;
    }

    public static class Manifest {
        public String cdn;
        public List<CacheFile> files;
        /** Файлы пользователя (settings.ini и т.п.): существующие НЕ перезаписываем. */
        public final Set<String> continueNames = new HashSet<>();
    }

    private static final Handler UI = new Handler(Looper.getMainLooper());

    // ---------- сетевая часть ----------

    private static HttpURLConnection open(String urlStr) throws Exception {
        URL url = new URL(urlStr);
        HttpURLConnection c = (HttpURLConnection) url.openConnection();
        c.setConnectTimeout(10000);
        c.setReadTimeout(30000);
        c.setRequestProperty("User-Agent", "SAMP-Mobile/2.11");
        return c;
    }

    public static String httpGet(String urlStr) throws Exception {
        HttpURLConnection c = open(urlStr);
        try {
            int code = c.getResponseCode();
            if (code != 200) throw new Exception("HTTP " + code + " for " + urlStr);
            InputStream in = new BufferedInputStream(c.getInputStream());
            StringBuilder sb = new StringBuilder();
            byte[] buf = new byte[16384];
            int n;
            while ((n = in.read(buf)) > 0) sb.append(new String(buf, 0, n, "UTF-8"));
            in.close();
            return sb.toString();
        } finally {
            c.disconnect();
        }
    }

    private static void downloadToFile(String urlStr, File dest) throws Exception {
        HttpURLConnection c = open(urlStr);
        try {
            int code = c.getResponseCode();
            if (code != 200) throw new Exception("HTTP " + code + " for " + urlStr);
            long total = c.getContentLength();
            File tmp = new File(dest.getParentFile(), dest.getName() + ".part");
            if (tmp.getParentFile() != null && !tmp.getParentFile().exists()) {
                tmp.getParentFile().mkdirs();
            }
            InputStream in = new BufferedInputStream(c.getInputStream());
            FileOutputStream out = new FileOutputStream(tmp);
            byte[] buf = new byte[65536];
            long got = 0;
            int n;
            while ((n = in.read(buf)) > 0) {
                out.write(buf, 0, n);
                got += n;
            }
            out.close();
            in.close();
            if (total > 0 && got != total) {
                tmp.delete();
                throw new Exception("Incomplete file: " + dest.getName() + " (" + got + "/" + total + ")");
            }
            if (dest.exists()) dest.delete();
            if (!tmp.renameTo(dest)) {
                tmp.delete();
                throw new Exception("Could not write " + dest.getName());
            }
        } finally {
            c.disconnect();
        }
    }

    // ---------- разбор манифеста ----------

    public static Manifest parseManifest(String json) throws Exception {
        JSONObject root = new JSONObject(json);
        Manifest m = new Manifest();
        m.cdn = root.getString("cdnCache");
        m.files = new ArrayList<>();
        JSONArray arr = root.getJSONArray("cache");
        for (int i = 0; i < arr.length(); i++) {
            JSONObject o = arr.getJSONObject(i);
            CacheFile f = new CacheFile();
            f.name = o.getString("name");
            f.path = o.optString("path", "");
            f.gpu = o.optString("gpu", "");
            JSONArray b = o.getJSONArray("bytes");
            f.bytes = (b != null && b.length() > 0) ? b.optLong(0, -1) : -1;
            m.files.add(f);
        }
        JSONArray cont = root.optJSONArray("filesContinue");
        if (cont != null) {
            for (int i = 0; i < cont.length(); i++) {
                String n = cont.optString(i, "");
                if (!n.isEmpty()) m.continueNames.add(n);
            }
        }
        return m;
    }

    /** Файлы, которые нужно скачать (чужие GPU-варианты пропускаем) */
    public static List<CacheFile> missingFiles(Manifest m, String baseDir, String gpuVariant) {
        List<CacheFile> need = new ArrayList<>();
        for (CacheFile f : m.files) {
            if (!f.gpu.isEmpty() && !f.gpu.equals(gpuVariant)) continue;
            File dest = new File(baseDir, f.path + File.separator + f.name);
            if (dest.exists()) {
                // настройки игрока (settings.ini, gta_sa.set) не трогаем никогда
                if (m.continueNames.contains(f.name)) continue;
                if (f.bytes > 0 && dest.length() == f.bytes) continue;
            }
            need.add(f);
        }
        return need;
    }

    // ---------- синхронизация (в фоне) ----------

    /** Скачать недостающие файлы. Вызывать НЕ из UI-потока. */
    public static void downloadList(Context context, String cdn, List<CacheFile> need, String baseDir, final Callback cb)
            throws Exception {
        final int total = need.size();
        long doneBytes = 0, totalBytes = 0;
        for (CacheFile f : need) totalBytes += f.bytes;

        for (int i = 0; i < total; i++) {
            final CacheFile f = need.get(i);
            String rel = (f.path.isEmpty() ? "" : f.path + "/") + f.name;
            final int idx = i;
            final long db = doneBytes;
            final long tb = totalBytes;
            post(cb, new Runnable() {
                @Override public void run() {
                    cb.onStatus(context.getString(R.string.download_progress_fmt, idx + 1, total, f.name));
                    cb.onProgress((int) (db * 100 / Math.max(tb, 1)));
                }
            });
            File dest = new File(baseDir, f.path + File.separator + f.name);
            downloadToFile(cdn + "/" + rel, dest);
            doneBytes += f.bytes;
        }
        post(cb, new Runnable() {
            @Override public void run() {
                cb.onStatus(context.getString(R.string.download_done));
                cb.onProgress(100);
            }
        });
    }

    private static void post(final Callback cb, final Runnable r) {
        UI.post(r);
    }
}
