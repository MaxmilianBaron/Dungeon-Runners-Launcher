package com.termux.x11;

import java.io.*;
import java.nio.charset.StandardCharsets;

/**
 * Session and area boundary for the renderer. The original client owns every
 * connection, character and spawn. No text from its event log is copied out.
 */
final class SceneRoute {
    private static final String BEGIN = "ZoneClient::EnterLoading Starting load of ";
    private static final String READY = "ClientEntityManager::processMessage(385) Now connected";
    private static final int CAP = 65536;
    private final SceneIndex book;
    private SceneIndex.Zone pending, current;
    private int epoch;
    private File file;
    private long offset, modified;
    private boolean incomplete, disconnectDialog;

    SceneRoute(SceneIndex index) { book = index; }
    SceneIndex.Zone zone() { return current; }
    int epoch() { return epoch; }

    private void leave() {
        current = pending = null;
        disconnectDialog = false;
        epoch = epoch == 0x7fffffff ? 1 : epoch + 1;
    }

    void event(String line) {
        int begin = line.indexOf(BEGIN);
        if (begin >= 0) {
            leave();
            String key = line.substring(begin + BEGIN.length()).trim();
            if (key.endsWith(".")) key = key.substring(0, key.length() - 1);
            pending = book.find(key);
        } else if (line.contains("ZoneClient::Leave") ||
                   line.contains("DRAuthClient::RecvLoginOk") ||
                   (disconnectDialog && line.contains("World::attachObjects"))) {
            leave();
        } else if (line.contains("DRAuthClient::CancelInternal")) {
            // The disconnect dialog still uses the active scene's HUD textures.
            // Release them when the next scene attaches, even without a zone leave.
            if (current != null) disconnectDialog = true;
            else if (pending != null) leave();
        } else if (pending != null && line.contains(READY)) {
            current = pending;
            pending = null;
        }
    }

    void begin(File f) {
        leave();
        file = f;
        offset = f.length();
        modified = f.lastModified();
        incomplete = false;
    }

    SceneIndex.Zone poll(File f) {
        long length = f.length(), m = f.lastModified();
        if (!f.equals(file) || length < offset || (length == offset && modified != m)) {
            leave();
            file = f;
            offset = 0;
            incomplete = false;
        }
        modified = m;
        if (length == offset) return current;
        if (length - offset > CAP) {
            leave();
            offset = length - CAP;
            incomplete = true;
        }
        try (RandomAccessFile in = new RandomAccessFile(f, "r")) {
            in.seek(offset);
            byte[] recent = new byte[(int)(length - offset)];
            in.readFully(recent);
            int start = 0;
            for (int i = 0; i < recent.length; i++) {
                if (recent[i] != '\n') continue;
                if (!incomplete && i - start <= 2048) {
                    event(new String(recent, start, i - start, StandardCharsets.ISO_8859_1));
                }
                incomplete = false;
                start = i + 1;
            }
            offset += start;
        } catch (IOException failure) {
            leave();
            offset = length;
        }
        return current;
    }
}
