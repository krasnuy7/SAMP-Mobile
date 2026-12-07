package com.gta.launcher.activity;

import android.graphics.Color;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageButton;
import android.widget.ProgressBar;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.recyclerview.widget.RecyclerView;

import com.gta.game.R;
import com.gta.launcher.model.ServerEntry;
import com.gta.launcher.net.ServerQuery;

import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Список избранных серверов: карточка с ▶, именем, адресом, онлайном и пингом. */
public class ServerListAdapter extends RecyclerView.Adapter<ServerListAdapter.Holder> {

    public interface Listener {
        void onPlay(ServerEntry entry);
        void onLongPress(ServerEntry entry);
    }

    private final List<ServerEntry> items;
    private final Listener listener;
    private final Map<ServerEntry, ServerQuery.Result> results = new HashMap<>();

    public ServerListAdapter(List<ServerEntry> items, Listener listener) {
        this.items = items;
        this.listener = listener;
    }

    public void setResult(ServerEntry entry, ServerQuery.Result result) {
        results.put(entry, result);
        int pos = items.indexOf(entry);
        if (pos >= 0) notifyItemChanged(pos);
    }

    public void clearResults() {
        results.clear();
    }

    @NonNull
    @Override
    public Holder onCreateViewHolder(@NonNull ViewGroup parent, int viewType) {
        View v = LayoutInflater.from(parent.getContext())
                .inflate(R.layout.server_item, parent, false);
        return new Holder(v);
    }

    @Override
    public void onBindViewHolder(@NonNull Holder h, int position) {
        final ServerEntry e = items.get(position);
        ServerQuery.Result r = results.get(e);

        String name = (e.name != null && !e.name.isEmpty()) ? e.name : e.address();
        if (r != null && r.hostname != null && !r.hostname.isEmpty()) name = r.hostname;
        h.name.setText(name);
        h.addr.setText(e.address());

        if (r != null && r.maxPlayers > 0) {
            h.players.setText(r.players + "/" + r.maxPlayers);
            int percent = (int) (r.players * 100L / r.maxPlayers);
            h.bar.setProgress(Math.max(0, Math.min(100, percent)));
            h.ping.setText(r.pingMs + " мс");
            h.ping.setTextColor(pingColor(r.pingMs));
        } else {
            h.players.setText(R.string.server_players_unknown);
            h.bar.setProgress(0);
            h.ping.setText(R.string.server_ping_unknown);
            h.ping.setTextColor(Color.parseColor("#A9B6DA"));
        }

        h.play.setOnClickListener(v -> listener.onPlay(e));
        h.itemView.setOnLongClickListener(v -> {
            listener.onLongPress(e);
            return true;
        });
    }

    @Override
    public int getItemCount() {
        return items.size();
    }

    private int pingColor(int ms) {
        if (ms < 0) return Color.parseColor("#A9B6DA");
        if (ms < 90) return Color.parseColor("#3DDC84");
        if (ms < 150) return Color.parseColor("#FFC857");
        return Color.parseColor("#FF6B6B");
    }

    static class Holder extends RecyclerView.ViewHolder {
        final ImageButton play;
        final TextView name, addr, players, ping;
        final ProgressBar bar;

        Holder(View v) {
            super(v);
            play = v.findViewById(R.id.serverPlay);
            name = v.findViewById(R.id.serverName);
            addr = v.findViewById(R.id.serverAddr);
            players = v.findViewById(R.id.serverPlayers);
            ping = v.findViewById(R.id.serverPing);
            bar = v.findViewById(R.id.serverBar);
        }
    }
}
