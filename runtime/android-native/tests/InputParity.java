package com.termux.x11;
public final class InputParity {
    public static void main(String[] args) {
        var a=new StringBuilder(); var b=new StringBuilder();
        var old=new Baseline((i,on)->a.append(i).append(on));
        var pad=new GameMovement((i,on)->b.append(i).append(on));
        var random=new java.util.Random(188);
        for(int i=0;i<200000;i++){
            float x=random.nextFloat()*2-1, y=random.nextFloat()*2-1;
            if(i%53==0)x=Float.NaN;
            if(i%37==0)y=Float.POSITIVE_INFINITY;
            if(i%67==0){old.releaseAll();pad.releaseAll();}
            old.update(x,y); pad.update(x,y);
            if(!a.toString().contentEquals(b))throw new AssertionError(i+" "+x+" "+y+" "+a+" vs "+b);
            a.setLength(0);b.setLength(0);
        }
        System.out.println("200000 Java/JNI input comparisons passed");
        for(int i=0;i<200000;i++){
            int width = 64 + random.nextInt(1024);
            float x=(random.nextFloat()*2-.5f)*width;
            float y=(random.nextFloat()*2-.5f)*width;
            if(i%71==0)x=Float.NaN;
            if(i%103==0)y=Float.NEGATIVE_INFINITY;
            if(i%67==0){old.releaseAll();pad.releaseAll();}
            if(old.stick(x,y,width)!=pad.stick(x,y,width) || !a.toString().contentEquals(b))
                throw new AssertionError(i+" stick position or key transition differs");
            a.setLength(0); b.setLength(0);
        }
        System.out.println("200000 Java/JNI stick samples and key transitions passed");
    }
}
