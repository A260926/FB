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

import bdsup2sub.bitmap.Bitmap;
import bdsup2sub.bitmap.Palette;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/**
 * Result of a {@link SequencePalettePlanner} run: the shared palette, one index
 * bitmap per input frame and the explainable bookkeeping of how source colors
 * were bound to palette slots. Nothing in here depends on pixel areas: a slot
 * number assigned to a stable color stays fixed for the whole sequence even if
 * the number of pixels using it changes between frames.
 */
public final class SequencePaletteResult {

    /** Per-color binding of one distinct source RGBA color to one palette slot. */
    public static final class SlotBinding {
        private final int slot;
        private final int argb;
        private final int frameCount;
        private final long pixelCount;
        private final boolean reserved;

        SlotBinding(int slot, int argb, int frameCount, long pixelCount, boolean reserved) {
            this.slot = slot;
            this.argb = argb;
            this.frameCount = frameCount;
            this.pixelCount = pixelCount;
            this.reserved = reserved;
        }

        public int getSlot() {
            return slot;
        }

        public int getArgb() {
            return argb;
        }

        /** Number of sequence frames in which the source color occurs. */
        public int getFrameCount() {
            return frameCount;
        }

        /** Total number of pixels of the source color across the sequence. */
        public long getPixelCount() {
            return pixelCount;
        }

        /** True when the slot was claimed through the reserved color list. */
        public boolean isReserved() {
            return reserved;
        }
    }

    /** Quantization bookkeeping for one frame. */
    public static final class FrameStats {
        private final int visiblePixels;
        private final int transparentPixels;
        private final long sumSquaredError;
        private final long maxSquaredError;

        FrameStats(int visiblePixels, int transparentPixels, long sumSquaredError, long maxSquaredError) {
            this.visiblePixels = visiblePixels;
            this.transparentPixels = transparentPixels;
            this.sumSquaredError = sumSquaredError;
            this.maxSquaredError = maxSquaredError;
        }

        public int getVisiblePixels() {
            return visiblePixels;
        }

        public int getTransparentPixels() {
            return transparentPixels;
        }

        /** Sum of premultiplied-color/alpha squared errors of visible pixels. */
        public long getSumSquaredError() {
            return sumSquaredError;
        }

        public long getMaxSquaredError() {
            return maxSquaredError;
        }
    }

    private final Palette palette;
    private final Bitmap[] bitmaps;
    private final int transparentIndex;
    private final int[] reservedIndices;
    private final List<SlotBinding> slotBindings;
    private final FrameStats[] frameStats;

    SequencePaletteResult(Palette palette, Bitmap[] bitmaps, int transparentIndex, int[] reservedIndices,
                          List<SlotBinding> slotBindings, FrameStats[] frameStats) {
        this.palette = palette;
        this.bitmaps = bitmaps;
        this.transparentIndex = transparentIndex;
        this.reservedIndices = reservedIndices;
        this.slotBindings = Collections.unmodifiableList(new ArrayList<SlotBinding>(slotBindings));
        this.frameStats = frameStats;
    }

    public Palette getPalette() {
        return palette;
    }

    public Bitmap[] getBitmaps() {
        return bitmaps;
    }

    public int getTransparentIndex() {
        return transparentIndex;
    }

    public int[] getReservedIndices() {
        return reservedIndices.clone();
    }

    public List<SlotBinding> getSlotBindings() {
        return slotBindings;
    }

    public FrameStats[] getFrameStats() {
        return frameStats;
    }

    /** Number of budget slots actually used by at least one visible pixel. */
    public int getUsedSlotCount() {
        return slotBindings.size();
    }

    /** Bindings of colors occurring in more than one frame, ordered by slot. */
    public List<SlotBinding> getStableBindings() {
        List<SlotBinding> stable = new ArrayList<SlotBinding>();
        for (SlotBinding binding : slotBindings) {
            if (binding.getFrameCount() > 1) {
                stable.add(binding);
            }
        }
        return stable;
    }

    public long getTotalSumSquaredError() {
        long total = 0;
        for (FrameStats stat : frameStats) {
            total += stat.getSumSquaredError();
        }
        return total;
    }
}
