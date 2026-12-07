package com.gta.launcher.util;

import android.content.Context;
import android.content.SharedPreferences;

import com.gta.launcher.model.ServerEntry;

import org.json.JSONArray;

import java.util.ArrayList;
import java.util.List;

/** Избранные серверы в SharedPreferences (JSON-массив). */
public final class FavoritesStore {
    private static final String PREFS = "launcher_servers";
    private static final String KEY = "favorites";

    private FavoritesStore() { }

    public static List<ServerEntry> load(Context context) {
        List<ServerEntry> out = new ArrayList<>();
        try {
            SharedPreferences sp = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
            String raw = sp.getString(KEY, "");
            if (raw == null || raw.isEmpty()) return out;
            JSONArray arr = new JSONArray(raw);
            for (int i = 0; i < arr.length(); i++) {
                out.add(ServerEntry.fromJson(arr.getJSONObject(i)));
            }
        } catch (Exception ignored) {
        }
        return out;
    }

    public static void save(Context context, List<ServerEntry> list) {
        try {
            JSONArray arr = new JSONArray();
            for (ServerEntry e : list) arr.put(e.toJson());
            context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
                    .edit().putString(KEY, arr.toString()).apply();
        } catch (Exception ignored) {
        }
    }
}
