package com.gta.launcher.model;

import org.json.JSONException;
import org.json.JSONObject;

/** Сервер в избранном: имя + host:port. */
public class ServerEntry {
    public String name;
    public String host;
    public int port;

    public ServerEntry(String name, String host, int port) {
        this.name = name != null ? name : "";
        this.host = host != null ? host : "";
        this.port = port;
    }

    public String address() {
        return host + ":" + port;
    }

    public JSONObject toJson() throws JSONException {
        JSONObject o = new JSONObject();
        o.put("name", name);
        o.put("host", host);
        o.put("port", port);
        return o;
    }

    public static ServerEntry fromJson(JSONObject o) {
        return new ServerEntry(
                o.optString("name", ""),
                o.optString("host", ""),
                o.optInt("port", 7777));
    }
}
