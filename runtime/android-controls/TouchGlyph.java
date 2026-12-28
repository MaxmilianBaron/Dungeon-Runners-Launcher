package com.termux.x11;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import java.util.ArrayList;

/** Small layered emblems. All geometry is built once, in a 32-unit square. */
final class TouchGlyph {
    private static final int IVORY = 0xffffe8ad, GOLD = 0xffedb651, DARK = 0xff482512;
    private static final class Layer {
        final Path path;
        final int color;
        final float stroke;
        Layer(Path path, int color, float stroke) {
            this.path = path;
            this.color = color;
            this.stroke = stroke;
        }
    }

    private final ArrayList<Layer> layers = new ArrayList<>();
    private void shape(Path path, int color) { layers.add(new Layer(path, color, 0)); }
    private void line(Path path, int color, float stroke) { layers.add(new Layer(path, color, stroke)); }
    private Path trace(float... points) {
        Path path = new Path();
        path.moveTo(points[0], points[1]);
        for (int i = 2; i < points.length; i += 2) path.lineTo(points[i], points[i+1]);
        return path;
    }
    private Path area(int color, float... points) {
        Path path = trace(points);
        path.close();
        shape(path, color);
        return path;
    }
    private Path box(int color, float x, float y, float w, float h, float r) {
        Path path = new Path();
        path.addRoundRect(x,y,x+w,y+h,r,r,Path.Direction.CW);
        shape(path,color);
        return path;
    }
    private void dot(int color, float x, float y, float r) { box(color,x-r,y-r,2*r,2*r,r); }

    static TouchGlyph forAction(String label) {
        switch (label) {
            case "Bag": case "Quests": case "Map": case "Skills":
            case "Esc": case "Loot": case "More": case "Slots":
                return new TouchGlyph(label);
            default: return null;
        }
    }

    private TouchGlyph(String label) {
        switch (label) {
            case "Bag":
                line(box(DARK,11,3,10,7,3),GOLD,1.8f);
                line(box(0xff874126,4,8,24,21,5),GOLD,1.6f);
                box(0xffb6612a,7,15,18,11,3);
                line(area(0xffcf7935,4,9,7,6,25,6,28,9,27,15,16,19,5,15),IVORY,1.4f);
                line(trace(9,8,9,14,10,24),DARK,2.4f);
                line(trace(23,8,23,14,22,24),DARK,2.4f);
                line(box(DARK,13,15,6,6,1.3f),IVORY,1.4f);
                dot(GOLD,16,18,1);
                break;
            case "Quests":
                line(area(0xffa5311f,2,7,11,7,16,9,21,7,30,7,30,27,19,27,16,29,13,27,2,27),GOLD,1.3f);
                area(IVORY,4,4,11,4,16,7,16,26,10,23,4,23);
                area(0xffffcc79,16,7,21,4,28,4,28,23,22,23,16,26);
                line(trace(16,7,16,25),0xff8a5423,1.4f);
                for (int i=0;i<3;i++) line(trace(7,10+i*4,12,11+i*4),0xff875126,1.4f);
                line(trace(22,9,22,15),0xff9f2419,3);
                dot(0xff9f2419,22,19,1.6f);
                break;
            case "Map":
                area(0xffddaa59,2,8,11,4,11,25,2,29);
                area(0xff80aa71,11,4,20,8,20,29,11,25);
                area(0xfff6d990,20,8,30,4,30,25,20,29);
                line(trace(2,8,11,4,20,8,30,4,30,25,20,29,11,25,2,29,2,8),IVORY,1.3f);
                line(trace(11,5,11,25),0xff815b32,1);
                line(trace(20,19,20,28),0xff815b32,1);
                line(trace(4,21,9,15,14,21,19,19,23,23,28,18),0xff266d77,2);
                Path pin = new Path();
                pin.moveTo(20,20);
                pin.cubicTo(16,15,10,9,15,4);
                pin.cubicTo(18,1,23,1,25,4);
                pin.cubicTo(30,9,24,15,20,20);
                shape(pin,0xffcb3823);
                line(pin,IVORY,1.25f);
                dot(IVORY,20,8.5f,2.6f);
                break;
            case "Skills":
                line(box(0xff183c63,4,4,24,24,12),0xff81cafa,1.4f);
                line(area(0xffffbc3e,18,2,25,2,17,13,24,13,10,30,14,18,7,18),IVORY,1.3f);
                area(0xffceefff,6,3,7,7,11,8,7,9,6,13,5,9,1,8,5,7);
                dot(0xffd5efff,26,22,1.7f);
                break;
            case "Esc":
                line(box(0xff693423,4,4,16,24,2),GOLD,1.7f);
                area(0xffb15e32,6,6,14,9,14,27,6,25);
                dot(IVORY,11,16,1.2f);
                line(trace(16,16,30,16,24,10),IVORY,2.6f);
                line(trace(30,16,24,22),IVORY,2.6f);
                break;
            case "Loot":
                line(box(0xff9a4324,2,7,28,20,3),GOLD,1.7f);
                box(0xffd47c30,4,9,24,5,2);
                line(trace(3,16,29,16),DARK,3.8f);
                line(trace(3,15,29,15),IVORY,1.4f);
                for(int i=8;i<=24;i+=16) line(trace(i,8,i,26),GOLD,2.4f);
                line(box(0xfff7c74d,12,13,8,9,2),DARK,1);
                dot(DARK,16,16,1.5f);
                line(trace(16,16,16,19),DARK,1.6f);
                area(IVORY,24,1,25,5,29,6,25,7,24,11,23,7,19,6,23,5);
                break;
            case "More": case "Slots":
                for(int i=0;i<4;i++) {
                    int x=5+(i%2)*13, y=5+(i/2)*13;
                    line(box(i==1 ? 0xffe6a543 : 0xff885026,x,y,9,9,2),IVORY,1.5f);
                    line(trace(x+2,y+2,x+7,y+2),GOLD,1);
                }
                break;
        }
    }

    void draw(Canvas canvas, Paint paint) {
        for(int i=0;i<layers.size();i++) {
            Layer l=layers.get(i);
            paint.setStyle(l.stroke > 0 ? Paint.Style.STROKE : Paint.Style.FILL);
            if(l.stroke>0) paint.setStrokeWidth(l.stroke);
            paint.setColor(l.color);
            canvas.drawPath(l.path,paint);
        }
    }
}
