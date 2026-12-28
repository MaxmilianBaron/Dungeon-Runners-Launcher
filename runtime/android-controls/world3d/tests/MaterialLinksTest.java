package com.termux.x11;
import java.io.*;
import java.util.Arrays;
import java.nio.file.Files;

public final class MaterialLinksTest {
    public static void main(String[] args) throws Exception {
        File original=new File(args[0]), output=new File(args[1]);
        if(original.getCanonicalPath().equals(output.getCanonicalPath())) throw new IllegalArgumentException("Need staging");
        File file=new File(output,"materials.idx.lights");
        MaterialLinks.prepare(original,file);
        byte[] first=Files.readAllBytes(file.toPath());
        if (first.length==0 || first.length%32!=0) throw new AssertionError("Invalid light map");
        MaterialLinks.prepare(original,file);
        if (!Arrays.equals(first,Files.readAllBytes(file.toPath()))) throw new AssertionError("Unstable lookup table");
        first[0]^=1;
        Files.write(file.toPath(),first);
        MaterialLinks.prepare(original,file);
        first[0]^=1;
        if (!Arrays.equals(first,Files.readAllBytes(file.toPath()))) throw new AssertionError("Damaged lookup table remained");
        System.out.println("Light map links "+first.length/32+", verified reuse and repair.");
    }
}
