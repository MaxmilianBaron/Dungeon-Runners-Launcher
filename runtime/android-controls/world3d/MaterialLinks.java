package com.termux.x11;

import java.io.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.regex.*;
import java.util.zip.*;

/** Resolve unambiguous light and terrain layers from the installed material definitions. */
final class MaterialLinks {
    private static final int MIB = 1024*1024, ROW = 44, WORDS = 8;
    private static final Pattern TEXTURE = Pattern.compile(
        "(?i)\\bfilename\\s*=\\s*\"?([^;\"\\r\\n]{1,128})\"?\\s*;\\s*name\\s*=\\s*\"?(diffuse2?|emissive)\"?\\s*;");
    private static final Pattern BLEND = Pattern.compile("(?i)\\beffect\\s*=\\s*\"?VertexBlend3\"?\\s*;");
    private MaterialLinks() {}
    private static void pair(Map<Integer,Integer> pairs,int base,int extra) {
        if(base<0 || extra<0 || base==extra)return;
        Integer old=pairs.put(base,extra);
        if(old!=null && old!=extra)pairs.put(base,-1);
    }
    private static void require(boolean valid) throws IOException {
        if (!valid) throw new IOException("Invalid material directory.");
    }
    static void prepare(File folder, File output) throws IOException {
        File idx = new File(folder,"game.pki"), pkg = new File(folder,"game.pkg");
        byte[] source = ShaderCache.read(idx, 2*MIB);
        String identity = "2 "+ShaderCache.hash(source);
        File stamp = new File(output.getParentFile(),output.getName()+".ready");
        if (stamp.isFile() && stamp.length() <= 256 && output.isFile() && output.length()<=MIB
                && output.length()%(4*WORDS)==0
                && new String(ShaderCache.read(stamp,256),StandardCharsets.US_ASCII)
                   .equals(identity+" "+ShaderCache.hash(ShaderCache.read(output,MIB)))) return;
        byte[] links = resolve(pkg,source);
        if (!output.getParentFile().mkdirs() && !output.getParentFile().isDirectory())
            throw new IOException("Missing material directory.");
        ShaderCache.atomic(output,links);
        ShaderCache.atomic(stamp,(identity+" "+ShaderCache.hash(links)).getBytes(StandardCharsets.US_ASCII));
    }
    private static byte[] record(RandomAccessFile input, ByteBuffer table, int row, int limit) throws IOException {
        int length = table.getInt(row+8), decoded = table.getInt(row+16), deflated = table.getInt(row+20);
        long from = Integer.toUnsignedLong(table.getInt(row+12));
        require(length>0 && length<=limit && decoded>0 && decoded<=limit && from>=16
                && from+length<=input.length() && (deflated==0 || deflated==1));
        byte[] bytes = new byte[length];
        input.seek(from); input.readFully(bytes);
        Adler32 sum = new Adler32(); sum.update(bytes);
        require((int)sum.getValue()==table.getInt(row+4));
        if (deflated==1) bytes = ShaderCache.inflate(bytes,decoded);
        require(bytes.length==decoded);
        return bytes;
    }
    private static byte[] resolve(File pkg, byte[] index) throws IOException {
        require(index.length>24);
        byte[] rows = ShaderCache.inflate(Arrays.copyOfRange(index,24,index.length),8*MIB);
        ByteBuffer table = ByteBuffer.wrap(rows).order(ByteOrder.LITTLE_ENDIAN);
        require(rows.length>=88);
        int[] first = new int[22];
        first[0]=84;
        for (int i=0;i<21;i++) {
            int n=table.getInt();
            require(n>=0 && n<=100000 && n*ROW<=rows.length-first[i]-4);
            first[i+1]=first[i]+n*ROW;
        }
        int strings=first[21]+4;
        require(strings<=rows.length && table.getInt(strings-4)==rows.length-strings);
        Map<String,Integer> images = new HashMap<>();
        for (int i=first[2];i<first[3];i+=ROW) {
            int offset=table.getInt(i);
            require(offset>=0 && offset<rows.length-strings);
            int start=strings+offset, end=start;
            while(end<rows.length && rows[end]!=0 && end-start<=1024) end++;
            require(end<rows.length && rows[end]==0);
            String key=new String(rows,start,end-start,StandardCharsets.UTF_8).toLowerCase(Locale.ROOT);
            if(images.put(key,i)!=null) images.put(key,-1);
        }
        Map<Integer,Integer> pairs = new TreeMap<>(), ground = new TreeMap<>();
        try (RandomAccessFile data=new RandomAccessFile(pkg,"r")) {
            for(int i=0;i<16;++i) require(data.read()==(index[8+i]&255));
            for (int i=first[10];i<first[11];i+=ROW) {
                if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException();
                if (table.getInt(i+16)>65536) continue;
                String config=new String(record(data,table,i,65536),StandardCharsets.ISO_8859_1);
                Matcher slots=TEXTURE.matcher(config);
                int image=-1, emission=-1, second=-1;
                while(slots.find()) {
                    int id=images.getOrDefault(slots.group(1).trim().toLowerCase(Locale.ROOT),-1);
                    if (slots.group(2).equalsIgnoreCase("diffuse")) image=id;
                    else if (slots.group(2).equalsIgnoreCase("diffuse2")) second=id;
                    else emission=id;
                }
                pair(pairs,image,emission);
                if (second>=0 && BLEND.matcher(config).find()) pair(ground,second,image);
            }
            int total=pairs.size()+ground.size();
            require(total<=32768);
            ByteBuffer output=ByteBuffer.allocate(total*WORDS*4).order(ByteOrder.LITTLE_ENDIAN);
            writeLinks(data,table,pairs,output,0);
            writeLinks(data,table,ground,output,2);
            return Arrays.copyOf(output.array(),output.position());
        }
    }
    private static void writeLinks(RandomAccessFile data, ByteBuffer table, Map<Integer,Integer> pairs,
                                   ByteBuffer output, int type) throws IOException {
            for (Map.Entry<Integer,Integer> link:pairs.entrySet()) {
                int i=link.getKey(), light=link.getValue();
                if (light<0 || table.getInt(i+16)>2*MIB) continue;
                byte[] source=record(data,table,i,2*MIB);
                int bytes=surfaceSize(source);
                if (bytes==0) continue;
                CRC32 crc=new CRC32(); crc.update(source,128,bytes);
                Adler32 adler=new Adler32(); adler.update(source,128,bytes);
                output.putInt((int)crc.getValue()).putInt((int)adler.getValue()).putInt(table.getInt(i+12));
                output.putInt(table.getInt(light+12)).putInt(table.getInt(light+8)).putInt(table.getInt(light+16))
                    .putInt(table.getInt(light+20)|type).putInt(table.getInt(light+4));
            }
    }
    private static int surfaceSize(byte[] bytes) {
        if(bytes.length<128) return 0;
        ByteBuffer dds=ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
        if (dds.getInt(0)!=0x20534444 || dds.getInt(4)!=124) return 0;
        int w=dds.getInt(16),h=dds.getInt(12),fmt=dds.getInt(84);
        if (w<1 || h<1 || w>4096 || h>4096 || (fmt!=0x31545844 && fmt!=0x33545844 && fmt!=0x35545844)) return 0;
        int n=((w+3)/4)*((h+3)/4)*(fmt==0x31545844?8:16);
        return n<=bytes.length-128?n:0;
    }
}
