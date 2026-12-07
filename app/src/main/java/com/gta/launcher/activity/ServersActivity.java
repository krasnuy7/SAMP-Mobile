package com.gta.launcher.activity;

import android.app.AlertDialog;
import android.app.Dialog;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.EditText;
import android.widget.TextView;
import android.widget.Toast;

import androidx.appcompat.app.AppCompatActivity;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;

import com.gta.game.R;
import com.gta.launcher.model.ServerEntry;
import com.gta.launcher.net.ServerQuery;
import com.gta.launcher.util.FavoritesStore;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.io.PrintWriter;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * Экран «СЕРВЕРЫ»: только Избранное (официальных нет — так решил игрок).
 * ▶ в карточке пишет host/port в settings.ini и возвращает RESULT_OK,
 * чтобы MainActivity проверила кеш и запустила игру.
 */
public class ServersActivity extends AppCompatActivity {

    private static final String GAME_DIR = "/storage/emulated/0/GTA";
    private static final String INI_PATH = GAME_DIR + "/SAMP/settings.ini";

    private final List<ServerEntry> servers = new ArrayList<>();
    private final Map<ServerEntry, ServerQuery.Result> results = new HashMap<>();
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private ServerListAdapter adapter;
    private TextView emptyText;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        try {
            setFullScreenMode();
            setContentView(R.layout.servers_activity);

            emptyText = findViewById(R.id.emptyText);
            RecyclerView list = findViewById(R.id.serversList);
            adapter = new ServerListAdapter(servers, new ServerListAdapter.Listener() {
                @Override
                public void onPlay(ServerEntry entry) {
                    showDetails(entry);
                }

                @Override
                public void onLongPress(ServerEntry entry) {
                    confirmDelete(entry);
                }
            });
            list.setLayoutManager(new LinearLayoutManager(this));
            list.setAdapter(adapter);

            findViewById(R.id.addServer).setOnClickListener(v -> showAddDialog());
            findViewById(R.id.navHome).setOnClickListener(v -> finish());
            findViewById(R.id.navPlay).setOnClickListener(v ->
                    showDetails(servers.isEmpty() ? null : servers.get(0)));
            findViewById(R.id.navSettings).setOnClickListener(v ->
                    startActivity(new Intent(this, SettingsActivity.class)));

            loadServers();
        } catch (Exception e) {
            Log.e("ServersActivity", "onCreate: " + e.getMessage(), e);
            finish();
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        queryAll();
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
                                | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
            } catch (Exception e) {
                Log.e("ServersActivity", "onWindowFocusChanged: " + e.getMessage());
            }
        }
    }

    private void loadServers() {
        servers.clear();
        servers.addAll(FavoritesStore.load(this));
        if (servers.isEmpty()) {
            String host = readIniValue("host");
            int port = readPort();
            if (host != null && !host.isEmpty()) {
                servers.add(new ServerEntry(host, host, port));
                FavoritesStore.save(this, servers);
            }
        }
        adapter.clearResults();
        adapter.notifyDataSetChanged();
        updateEmpty();
    }

    private void updateEmpty() {
        if (emptyText != null) {
            emptyText.setVisibility(servers.isEmpty() ? View.VISIBLE : View.GONE);
        }
    }

    private void queryAll() {
        for (final ServerEntry e : servers) {
            new Thread(() -> {
                final ServerQuery.Result r = ServerQuery.query(e.host, e.port, 1500);
                mainHandler.post(() -> {
                    results.put(e, r);
                    if (adapter != null) adapter.setResult(e, r);
                });
            }).start();
        }
    }

    /** Bottom sheet с деталями сервера (▶ на экране серверов и большая ▶ внизу). */
    private void showDetails(final ServerEntry e) {
        if (e == null) {
            Toast.makeText(this, R.string.server_details_no_servers, Toast.LENGTH_SHORT).show();
            return;
        }
        final Dialog dialog = new Dialog(this);
        dialog.setContentView(R.layout.dialog_server_details);

        TextView name = dialog.findViewById(R.id.detailsName);
        TextView addr = dialog.findViewById(R.id.detailsAddr);
        TextView players = dialog.findViewById(R.id.detailsPlayers);
        TextView ping = dialog.findViewById(R.id.detailsPing);
        TextView language = dialog.findViewById(R.id.detailsLanguage);
        final EditText nick = dialog.findViewById(R.id.detailsNick);

        final ServerQuery.Result r = results.get(e);
        String title = (e.name != null && !e.name.isEmpty()) ? e.name : e.address();
        if (r != null && r.hostname != null && !r.hostname.isEmpty()) title = r.hostname;
        name.setText(title);
        addr.setText(e.host + " · ПОРТ " + e.port);

        if (r != null && r.maxPlayers > 0) {
            players.setText(r.players + "/" + r.maxPlayers);
        } else {
            players.setText(R.string.server_details_unknown);
        }
        if (r != null && r.pingMs >= 0) {
            ping.setText(r.pingMs + " мс");
            ping.setTextColor(pingColor(r.pingMs));
        } else {
            ping.setText(R.string.server_details_unknown);
            ping.setTextColor(Color.WHITE);
        }
        if (r != null && r.language != null && !r.language.isEmpty()) {
            language.setText(r.language);
        } else {
            language.setText(R.string.server_details_unknown);
        }

        final String savedNick = readIniValue("name");
        if (savedNick != null) nick.setText(savedNick);

        dialog.findViewById(R.id.detailsBack).setOnClickListener(v -> dialog.dismiss());
        dialog.findViewById(R.id.detailsConnect).setOnClickListener(v -> {
            String newNick = nick.getText().toString().trim();
            if (newNick.isEmpty() && savedNick != null) newNick = savedNick;
            dialog.dismiss();
            connect(e, newNick);
        });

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

    private int pingColor(int ms) {
        if (ms < 0) return Color.parseColor("#A9B6DA");
        if (ms < 90) return Color.parseColor("#3DDC84");
        if (ms < 150) return Color.parseColor("#FFC857");
        return Color.parseColor("#FF6B6B");
    }

    private void connect(ServerEntry e, String nick) {
        if (writeIni(e.host, e.port, nick)) {

            Toast.makeText(this, getString(R.string.server_connecting, e.address()),
                    Toast.LENGTH_SHORT).show();
            setResult(RESULT_OK);
            finish();
        } else {
            Toast.makeText(this, R.string.server_ini_error, Toast.LENGTH_LONG).show();
        }
    }

    private void showAddDialog() {
        final Dialog dialog = new Dialog(this);
        dialog.setContentView(R.layout.dialog_add_server);
        final EditText nameEt = dialog.findViewById(R.id.serverNameInput);
        final EditText addrEt = dialog.findViewById(R.id.serverAddressInput);

        dialog.findViewById(R.id.btnCancel).setOnClickListener(v -> dialog.dismiss());
        dialog.findViewById(R.id.btnAdd).setOnClickListener(v -> {
            String addr = addrEt.getText().toString().trim();
            String host;
            int port = 7777;
            int colon = addr.lastIndexOf(':');
            if (colon > 0) {
                host = addr.substring(0, colon).trim();
                try {
                    port = Integer.parseInt(addr.substring(colon + 1).trim());
                } catch (Exception ex) {
                    port = -1;
                }
            } else {
                host = addr;
            }
            if (host.isEmpty() || port <= 0 || port > 65535) {
                Toast.makeText(this, R.string.server_bad_address, Toast.LENGTH_SHORT).show();
                return;
            }
            String name = nameEt.getText().toString().trim();
            if (name.isEmpty()) name = host;
            servers.add(new ServerEntry(name, host, port));
            FavoritesStore.save(this, servers);
            adapter.notifyItemInserted(servers.size() - 1);
            updateEmpty();
            queryAll();
            dialog.dismiss();
        });

        dialog.show();
        Window w = dialog.getWindow();
        if (w != null) {
            w.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
            w.setLayout(WindowManager.LayoutParams.MATCH_PARENT, WindowManager.LayoutParams.WRAP_CONTENT);
        }
    }

    private void confirmDelete(final ServerEntry e) {
        new AlertDialog.Builder(this)
                .setTitle(R.string.server_delete_title)
                .setMessage(getString(R.string.server_delete_message, e.address()))
                .setPositiveButton(R.string.server_delete, (d, which) -> {
                    servers.remove(e);
                    FavoritesStore.save(this, servers);
                    adapter.notifyDataSetChanged();
                    updateEmpty();
                })
                .setNegativeButton(R.string.server_cancel, null)
                .show();
    }

    private void openAppSettings() {
        try {
            startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                    Uri.parse("package:" + getPackageName())));
        } catch (Exception e) {
            Log.e("ServersActivity", "openAppSettings: " + e.getMessage());
        }
    }

    private int readPort() {
        String s = readIniValue("port");
        try {
            return Integer.parseInt(s);
        } catch (Exception e) {
            return 7777;
        }
    }

    private String readIniValue(String key) {
        File f = new File(INI_PATH);
        boolean inClient = false;
        try (BufferedReader r = new BufferedReader(
                new InputStreamReader(new FileInputStream(f), "UTF-8"))) {
            String line;
            while ((line = r.readLine()) != null) {
                String t = line.trim();
                if (t.startsWith("[")) {
                    inClient = t.equalsIgnoreCase("[client]");
                    continue;
                }
                if (!inClient) continue;
                if (t.toLowerCase().startsWith(key + "=")) {
                    String v = t.substring(key.length() + 1).trim();
                    if (!v.isEmpty()) return v;
                }
            }
        } catch (Exception ignored) {
        }
        return null;
    }

    /** Прописать host/port/ник в [client] settings.ini, не трогая остальные строки. */
    private boolean writeIni(String host, int port, String name) {
        File f = new File(INI_PATH);
        List<String> out = new ArrayList<>();
        boolean hostSet = false, portSet = false, nameSet = false, inClient = false;
        int clientIdx = -1;
        try {
            if (f.exists()) {
                try (BufferedReader r = new BufferedReader(
                        new InputStreamReader(new FileInputStream(f), "UTF-8"))) {
                    String line;
                    while ((line = r.readLine()) != null) {
                        String t = line.trim();
                        if (t.startsWith("[")) {
                            inClient = t.equalsIgnoreCase("[client]");
                            if (inClient) clientIdx = out.size();
                            out.add(line);
                            continue;
                        }
                        if (inClient && t.toLowerCase().startsWith("host=")) {
                            out.add("host=" + host);
                            hostSet = true;
                            continue;
                        }
                        if (inClient && t.toLowerCase().startsWith("port=")) {
                            out.add("port=" + port);
                            portSet = true;
                            continue;
                        }
                        if (inClient && t.toLowerCase().startsWith("name=")) {
                            if (name != null && !name.isEmpty()) {
                                out.add("name=" + name);
                            } else {
                                out.add(line);
                            }
                            nameSet = true;
                            continue;
                        }
                        out.add(line);
                    }
                }
            }
            if (clientIdx < 0) {
                out.add("[client]");
                clientIdx = out.size() - 1;
            }
            if (!hostSet) out.add(Math.min(clientIdx + 1, out.size()), "host=" + host);
            if (!portSet) out.add(Math.min(clientIdx + 2, out.size()), "port=" + port);
            if (!nameSet && name != null && !name.isEmpty()) {
                out.add(Math.min(clientIdx + 3, out.size()), "name=" + name);
            }

            try (PrintWriter w = new PrintWriter(
                    new OutputStreamWriter(new FileOutputStream(f), "UTF-8"))) {
                for (String l : out) w.println(l);
            }
            return true;
        } catch (Exception e) {
            Log.e("ServersActivity", "writeIni: " + e.getMessage(), e);
            return false;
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
            Log.e("ServersActivity", "setFullScreenMode: " + e.getMessage());
        }
    }
}
