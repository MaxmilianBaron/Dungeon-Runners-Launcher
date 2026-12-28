package com.termux.x11;
import java.io.*;
import java.util.Arrays;
import java.nio.file.Files;
public final class MaterialTest {
    public static void main(String[] args) throws Exception {
        File original=new File(args[0]), output=new File(args[1]);
        if(original.getCanonicalPath().equals(output.getCanonicalPath())) throw new IllegalArgumentException("Need staging");
        MobilePackage cache=new MobilePackage(output,128,false);
        File data=new File(original,"game.pkg"), index=new File(original,"game.pki");
        if(!cache.prepare(data,index,"testing"))throw new AssertionError("Cache unavailable");
        File map=new File(output,"materials.idx");
        byte[] before=Files.readAllBytes(map.toPath());
        if(before.length%28!=0||before.length==0)throw new AssertionError("Missing recovery index");
        if(!cache.prepare(data,index,"testing")||!Arrays.equals(before,Files.readAllBytes(map.toPath())))
             throw new AssertionError("Original source mapping changed on reuse");
        System.out.println("Source lookups "+before.length/28+" records, secondary client cache "+cache.data.length());
    }
}
