package com.termux.x11;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InterruptedIOException;
import java.security.MessageDigest;

final class RuntimeFiles {
    /** The caller owns validation, committing the pending file and cleanup. */
    static long copyPending(File source, File pending, MessageDigest digest) throws IOException {
        long length = 0;
        try (FileInputStream input = new FileInputStream(source);
             FileOutputStream output = new FileOutputStream(pending)) {
            byte[] block = new byte[131072];
            int count;
            while ((count = input.read(block)) != -1) {
                if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException();
                output.write(block, 0, count);
                if (digest != null) digest.update(block, 0, count);
                length += count;
            }
            output.getFD().sync();
        }
        return length;
    }
}
