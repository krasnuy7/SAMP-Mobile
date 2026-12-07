package com.gta.launcher.net;

import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.nio.charset.Charset;

/**
 * Опрос SA:MP-сервера (0.3.7): пакет "SAMP" + ip + port + 'i'.
 * Возвращает пинг и онлайн/макс; имя сервера — как пришло (CP1251).
 */
public final class ServerQuery {

    public static class Result {
        public int pingMs = -1;
        public int players = -1;
        public int maxPlayers = -1;
        public String hostname = null;
        public String gamemode = null;
        public String language = null;
    }

    private ServerQuery() { }

    public static Result query(String host, int port, int timeoutMs) {
        DatagramSocket socket = null;
        try {
            InetAddress addr = InetAddress.getByName(host);
            byte[] ip = addr.getAddress();
            if (ip == null || ip.length != 4) return null; // только IPv4

            byte[] req = new byte[11];
            req[0] = 'S';
            req[1] = 'A';
            req[2] = 'M';
            req[3] = 'P';
            System.arraycopy(ip, 0, req, 4, 4);
            req[8] = (byte) (port & 0xFF);
            req[9] = (byte) ((port >> 8) & 0xFF);
            req[10] = 'i';

            socket = new DatagramSocket();
            socket.setSoTimeout(timeoutMs);

            DatagramPacket out = new DatagramPacket(req, req.length, addr, port);
            long t0 = System.nanoTime();
            socket.send(out);

            byte[] buf = new byte[2048];
            DatagramPacket in = new DatagramPacket(buf, buf.length);
            socket.receive(in);
            int ping = (int) ((System.nanoTime() - t0) / 1_000_000L);

            byte[] d = in.getData();
            int len = in.getLength();
            if (len < 16 || d[10] != 'i') return null;

            int off = 12; // 11 = opcode, 12 = password flag
            int players = (d[off] & 0xFF) | ((d[off + 1] & 0xFF) << 8);
            off += 2;
            int maxPlayers = (d[off] & 0xFF) | ((d[off + 1] & 0xFF) << 8);
            off += 2;
            int nameLen = (d[off] & 0xFF) | ((d[off + 1] & 0xFF) << 8)
                    | ((d[off + 2] & 0xFF) << 16) | ((d[off + 3] & 0xFF) << 24);
            off += 4;
            String hostname = null;
            if (nameLen > 0 && off + nameLen <= len) {
                hostname = decode(d, off, nameLen);
            }
            off += Math.max(0, nameLen);

            String gamemode = null;
            if (off + 4 <= len) {
                int gmLen = readInt(d, off);
                off += 4;
                if (gmLen > 0 && off + gmLen <= len) {
                    gamemode = decode(d, off, gmLen);
                }
                off += Math.max(0, gmLen);
            }

            String language = null;
            if (off + 4 <= len) {
                int langLen = readInt(d, off);
                off += 4;
                if (langLen > 0 && off + langLen <= len) {
                    language = decode(d, off, langLen);
                }
            }

            Result r = new Result();
            r.pingMs = ping;
            r.players = players;
            r.maxPlayers = maxPlayers;
            r.hostname = hostname;
            r.gamemode = gamemode;
            r.language = language;
            return r;
        } catch (Exception e) {
            return null;
        } finally {
            if (socket != null) socket.close();
        }
    }

    private static int readInt(byte[] d, int off) {
        return (d[off] & 0xFF) | ((d[off + 1] & 0xFF) << 8)
                | ((d[off + 2] & 0xFF) << 16) | ((d[off + 3] & 0xFF) << 24);
    }

    private static String decode(byte[] d, int off, int len) {
        try {
            return new String(d, off, len, Charset.forName("windows-1251")).trim();
        } catch (Exception e) {
            return new String(d, off, len).trim();
        }
    }
}
