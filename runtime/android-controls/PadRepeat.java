package com.termux.x11;

import android.net.LocalSocket;
import android.net.LocalSocketAddress;
import android.view.KeyEvent;
import java.io.DataInputStream;
import java.io.File;
import java.io.IOException;
import java.util.BitSet;
import java.util.concurrent.Executors;
import java.util.concurrent.ExecutorService;

// The embedded X server synthesizes repeated presses for held keys.
// Scope the X11 repeat mask to virtual pad gestures only.
final class PadRepeat {
    private static final ExecutorService queue = Executors.newSingleThreadExecutor();
    private final BitSet changed = new BitSet(256);
    private LocalSocket socket;

    void key(File files, int code, boolean down) {
        final int key;
        switch (code) {
            // Embedded Xorg evdev layout (Linux key + 8).
            case KeyEvent.KEYCODE_Q: key = 24; break;
            case KeyEvent.KEYCODE_W: key = 25; break;
            case KeyEvent.KEYCODE_E: key = 26; break;
            case KeyEvent.KEYCODE_A: key = 38; break;
            case KeyEvent.KEYCODE_S: key = 39; break;
            case KeyEvent.KEYCODE_D: key = 40; break;
            case KeyEvent.KEYCODE_PAGE_UP: key = 112; break;
            case KeyEvent.KEYCODE_PAGE_DOWN: key = 117; break;
            default: return;
        }
        queue.execute(() -> update(files, key, down));
    }

    private boolean repeats(int key) throws IOException {
        socket.getOutputStream().write(new byte[]{103,0,1,0}); // GetKeyboardControl
        byte[] reply = new byte[52];
        new DataInputStream(socket.getInputStream()).readFully(reply);
        if (reply[0] != 1 || reply[4] != 5) throw new IOException("X11 keyboard reply");
        return (reply[20 + key/8] & (1 << (key%8))) != 0;
    }

    private void update(File files, int key, boolean down) {
        if (changed.get(key) == down) return;
        for (int attempt = 0; attempt < 2; attempt++) {
            try {
                apply(files, key, down);
                return;
            } catch (IOException ignored) {
                close();
                if (down) return;
            } finally {
                if (changed.isEmpty()) close();
            }
        }
    }

    private void apply(File files, int key, boolean down) throws IOException {
        if (socket == null) {
            socket = new LocalSocket();
            File display = new File(files, "game-runtime/rootfs/tmp/.X11-unix/X7");
            socket.connect(new LocalSocketAddress(display.getPath(), LocalSocketAddress.Namespace.FILESYSTEM));
            socket.setSoTimeout(250);
            socket.getOutputStream().write(new byte[]{108,0,11,0,0,0,0,0,0,0,0,0});
            DataInputStream in = new DataInputStream(socket.getInputStream());
            byte[] setup = new byte[8];
            in.readFully(setup);
            if (setup[0] != 1) throw new IOException("X11 setup");
            int words = (setup[6]&255) | ((setup[7]&255)<<8);
            in.readFully(new byte[words*4]);
        }
        if (down) {
            if (!repeats(key)) return;
            changed.set(key);
        }
        // ChangeKeyboardControl, KBKey | KBAutoRepeatMode
        socket.getOutputStream().write(new byte[]{102,0,4,0,(byte)192,0,0,0,
                (byte)key,0,0,0,(byte)(down?0:1),0,0,0});
        if (!down) {
            // Complete the round trip before closing the last gesture socket.
            if (!repeats(key)) throw new IOException("Repeat flag not restored");
            changed.clear(key);
        }
    }

    private void close() {
        if (socket != null) {
            try { socket.close(); } catch (IOException ignored) {}
            socket = null;
        }
    }
}
