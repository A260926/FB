/*
 * Copyright 2014 Volker Oth (0xdeadbeef) / Miklos Juhasz (mjuhasz)
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *    http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
package bdsup2sub.supstream.bd;

/**
 * One time ordered RGBA caption frame participating in a shared palette sequence.
 * The pixel buffer holds packed 0xAARRGGBB values in top-to-bottom, left-to-right
 * order. The start/end timestamps use the same 90kHz PTS resolution as ordinary
 * BD-SUP captions so the written display sets keep their usual timing.
 */
public final class SequenceFrame {

    private final int[] argbPixels;
    private final int width;
    private final int height;
    private final int xOffset;
    private final int yOffset;
    private final long startTimePTS;
    private final long endTimePTS;
    private final boolean forced;

    public SequenceFrame(int[] argbPixels, int width, int height, int xOffset, int yOffset,
                         long startTimePTS, long endTimePTS, boolean forced) {
        if (width <= 0 || height <= 0) {
            throw new IllegalArgumentException("Illegal frame dimension " + width + "x" + height);
        }
        if (argbPixels == null || argbPixels.length != width * height) {
            throw new IllegalArgumentException("Pixel buffer does not match frame dimension");
        }
        if (endTimePTS <= startTimePTS) {
            throw new IllegalArgumentException("End time must be after start time");
        }
        this.argbPixels = new int[argbPixels.length];
        System.arraycopy(argbPixels, 0, this.argbPixels, 0, argbPixels.length);
        this.width = width;
        this.height = height;
        this.xOffset = xOffset;
        this.yOffset = yOffset;
        this.startTimePTS = startTimePTS;
        this.endTimePTS = endTimePTS;
        this.forced = forced;
    }

    public int[] getArgbPixels() {
        int[] copy = new int[argbPixels.length];
        System.arraycopy(argbPixels, 0, copy, 0, argbPixels.length);
        return copy;
    }

    /** Direct (read only by convention) access to the packed pixel buffer. */
    int[] argbPixels() {
        return argbPixels;
    }

    public int getWidth() {
        return width;
    }

    public int getHeight() {
        return height;
    }

    public int getXOffset() {
        return xOffset;
    }

    public int getYOffset() {
        return yOffset;
    }

    public long getStartTimePTS() {
        return startTimePTS;
    }

    public long getEndTimePTS() {
        return endTimePTS;
    }

    public boolean isForced() {
        return forced;
    }
}
