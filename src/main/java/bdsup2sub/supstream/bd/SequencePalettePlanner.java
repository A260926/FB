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
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Plans the palette usage of a time ordered sequence of RGBA caption frames against
 * one shared color budget (at most 256 entries, one of them fully transparent).
 * <p>
 * The assignment is explainable and deterministic:
 * <ul>
 *     <li>fully transparent pixels (alpha == 0) always land on the same transparent
 *     slot, contribute no error and carry no residual from previous frames</li>
 *     <li>each distinct visible source color is bound to exactly one budget slot by
 *     nearest distance in premultiplied ARGB space (premultiplied R/G/B plus alpha),
 *     ties breaking to the lowest slot index</li>
 *     <li>reserved colors are pinned first to their nearest still-free budget slot
 *     and those slots are withheld from ordinary colors</li>
 *     <li>slot selection only looks at color identity, never at pixel area: a stable
 *     color keeps its slot number for the whole sequence even if its area changes</li>
 *     <li>identical input pixels therefore quantize to the same index in every frame</li>
 * </ul>
 * Everything runs in integer arithmetic, so identical inputs and parameters always
 * produce identical results.
 */
public final class SequencePalettePlanner {

    /** Aggregated bookkeeping for one distinct source color. */
    private static final class ColorInfo {
        final int argb;
        int frameCount;
        long pixelCount;

        ColorInfo(int argb) {
            this.argb = argb;
        }
    }

    private final Palette budget;
    private final int[] reservedArgb;
    private final int transparentIndex;
    private final int[] budgetAlpha;
    private final int[] budgetPremultipliedR;
    private final int[] budgetPremultipliedG;
    private final int[] budgetPremultipliedB;

    public SequencePalettePlanner(Palette budget, int[] reservedArgb) throws SequencePaletteException {
        if (budget == null) {
            throw new IllegalArgumentException("Color budget must not be null");
        }
        if (budget.getSize() > 256 || budget.getSize() <= 0) {
            throw new SequencePaletteException("Color budget must contain between 1 and 256 entries, found "
                    + budget.getSize() + ".");
        }
        this.budget = new Palette(budget);
        this.reservedArgb = reservedArgb == null ? new int[0] : reservedArgb.clone();
        this.transparentIndex = findTransparentSlot(this.budget);
        this.budgetAlpha = new int[budget.getSize()];
        this.budgetPremultipliedR = new int[budget.getSize()];
        this.budgetPremultipliedG = new int[budget.getSize()];
        this.budgetPremultipliedB = new int[budget.getSize()];
        for (int slot = 0; slot < budget.getSize(); slot++) {
            int alpha = budget.getAlpha(slot);
            budgetAlpha[slot] = alpha;
            budgetPremultipliedR[slot] = premultiply(budget.getR()[slot] & 0xff, alpha);
            budgetPremultipliedG[slot] = premultiply(budget.getG()[slot] & 0xff, alpha);
            budgetPremultipliedB[slot] = premultiply(budget.getB()[slot] & 0xff, alpha);
        }
        validateReservedColors();
    }

    /**
     * Plan all frames. The frames must be ordered by presentation time; their
     * dimensions may differ (each display set carries its own window anyway).
     */
    public SequencePaletteResult plan(List<SequenceFrame> frames) throws SequencePaletteException {
        if (frames == null || frames.isEmpty()) {
            throw new IllegalArgumentException("At least one frame is required for a sequence.");
        }
        for (SequenceFrame frame : frames) {
            if (frame == null) {
                throw new IllegalArgumentException("Sequence frames must not be null.");
            }
        }

        Map<Integer, ColorInfo> colorInfos = collectColors(frames);
        int[] reservedSlots = pinReservedSlots();
        checkBudgetCapacity(colorInfos, reservedSlots);

        Map<Integer, Integer> slotByColor = assignSlots(colorInfos, reservedSlots);
        return buildResult(frames, colorInfos, slotByColor, reservedSlots);
    }

    private static int findTransparentSlot(Palette palette) throws SequencePaletteException {
        for (int i = 0; i < palette.getSize(); i++) {
            if (palette.getAlpha(i) == 0) {
                return i;
            }
        }
        throw new SequencePaletteException("Color budget contains no fully transparent slot.");
    }

    private void validateReservedColors() throws SequencePaletteException {
        for (int i = 0; i < reservedArgb.length; i++) {
            for (int j = 0; j < i; j++) {
                if (reservedArgb[i] == reservedArgb[j]) {
                    throw new SequencePaletteException("Duplicate reserved color 0x"
                            + String.format("%08X", reservedArgb[i]) + " at positions " + j + " and " + i + ".");
                }
            }
        }
    }

    /**
     * Bind each reserved color to its nearest still-free budget slot. Fully
     * transparent reserved colors pin the transparent slot. Two reserved colors
     * collapsing onto one slot (because no free slot remains) is reported.
     */
    private int[] pinReservedSlots() throws SequencePaletteException {
        int[] slots = new int[reservedArgb.length];
        boolean[] occupied = new boolean[budget.getSize()];
        for (int i = 0; i < reservedArgb.length; i++) {
            int argb = reservedArgb[i];
            int slot;
            if (((argb >>> 24) & 0xff) == 0) {
                slot = transparentIndex;
            } else {
                slot = nearestSlot(argb, occupied);
            }
            if (slot < 0 || occupied[slot]) {
                throw new SequencePaletteException("Reserved colors cannot be bound to distinct budget slots"
                        + " (color 0x" + String.format("%08X", argb) + " ran out of free slots).");
            }
            occupied[slot] = true;
            slots[i] = slot;
        }
        return slots;
    }

    private void checkBudgetCapacity(Map<Integer, ColorInfo> colorInfos, int[] reservedSlots)
            throws SequencePaletteException {
        int capacity = budget.getSize() - 1; // the transparent slot is unavailable to visible colors
        boolean[] reservedVisible = new boolean[budget.getSize()];
        int extraReserved = 0;
        for (int i = 0; i < reservedArgb.length; i++) {
            if (((reservedArgb[i] >>> 24) & 0xff) == 0) {
                continue; // transparent reservation reuses the transparent slot
            }
            int slot = reservedSlots[i];
            if (!reservedVisible[slot]) {
                reservedVisible[slot] = true;
                if (!colorInfos.containsKey(reservedArgb[i])) {
                    extraReserved++; // reserved but unused by any frame still occupies a slot
                }
            }
        }
        int needed = colorInfos.size() + extraReserved;
        if (needed > capacity) {
            throw new SequencePaletteException("Shared color budget insufficient: sequence needs " + needed
                    + " visible color slots but the budget provides only " + capacity
                    + " (plus one transparent slot).");
        }
    }

    private Map<Integer, ColorInfo> collectColors(List<SequenceFrame> frames) {
        Map<Integer, ColorInfo> colorInfos = new LinkedHashMap<Integer, ColorInfo>();
        for (SequenceFrame frame : frames) {
            int[] pixels = frame.argbPixels();
            Map<Integer, Boolean> seenInFrame = new HashMap<Integer, Boolean>();
            for (int pixel : pixels) {
                if (((pixel >>> 24) & 0xff) == 0) {
                    continue; // fully transparent pixels share the fixed transparent slot
                }
                ColorInfo info = colorInfos.get(pixel);
                if (info == null) {
                    info = new ColorInfo(pixel);
                    colorInfos.put(pixel, info);
                }
                info.pixelCount++;
                if (!seenInFrame.containsKey(pixel)) {
                    seenInFrame.put(pixel, Boolean.TRUE);
                    info.frameCount++;
                }
            }
        }
        return colorInfos;
    }

    /**
     * Assign one budget slot per distinct visible color. Reserved colors use their
     * pinned slots; ordinary colors pick the nearest non-reserved, non-transparent
     * slot. Iteration order is first occurrence, ties break on the lowest slot.
     */
    private Map<Integer, Integer> assignSlots(Map<Integer, ColorInfo> colorInfos, int[] reservedSlots)
            throws SequencePaletteException {
        boolean[] withheld = new boolean[budget.getSize()];
        withheld[transparentIndex] = true;
        for (int slot : reservedSlots) {
            withheld[slot] = true;
        }

        Map<Integer, Integer> assignment = new LinkedHashMap<Integer, Integer>();

        // reserved colors first so their identity is documented before ordinary colors
        for (int i = 0; i < reservedArgb.length; i++) {
            int argb = reservedArgb[i];
            if (((argb >>> 24) & 0xff) > 0) {
                assignment.put(argb, reservedSlots[i]);
            }
        }

        // colors are visited in first-occurrence order which makes the slot numbers explainable
        for (ColorInfo info : colorInfos.values()) {
            if (assignment.containsKey(info.argb)) {
                continue; // pinned reserved color
            }
            int slot = nearestSlot(info.argb, withheld);
            if (slot < 0) {
                throw new SequencePaletteException("No free budget slot left for color 0x"
                        + String.format("%08X", info.argb) + ".");
            }
            assignment.put(info.argb, slot);
        }

        return assignment;
    }

    /**
     * Nearest available budget slot for a visible source color in premultiplied
     * ARGB space. The transparent slot and every withheld (already reserved) slot
     * are excluded. Ties break to the lowest slot index.
     */
    private int nearestSlot(int argb, boolean[] withheld) {
        int best = -1;
        long bestDistance = Long.MAX_VALUE;
        int alpha = (argb >>> 24) & 0xff;
        int pr = premultiply((argb >> 16) & 0xff, alpha);
        int pg = premultiply((argb >> 8) & 0xff, alpha);
        int pb = premultiply(argb & 0xff, alpha);
        for (int slot = 0; slot < budget.getSize(); slot++) {
            if (withheld[slot]) {
                continue;
            }
            long distance = premultipliedDistance(pr, pg, pb, alpha, slot);
            if (distance < bestDistance || (distance == bestDistance && slot < best)) {
                bestDistance = distance;
                best = slot;
            }
        }
        return best;
    }

    private long premultipliedDistance(int pr, int pg, int pb, int alpha, int slot) {
        long dr = pr - budgetPremultipliedR[slot];
        long dg = pg - budgetPremultipliedG[slot];
        long db = pb - budgetPremultipliedB[slot];
        long da = alpha - budgetAlpha[slot];
        return dr * dr + dg * dg + db * db + da * da;
    }

    private static int premultiply(int channel, int alpha) {
        return (channel * alpha) / 255;
    }

    private SequencePaletteResult buildResult(List<SequenceFrame> frames, Map<Integer, ColorInfo> colorInfos,
                                              Map<Integer, Integer> slotByColor, int[] reservedSlots) {
        Bitmap[] bitmaps = new Bitmap[frames.size()];
        SequencePaletteResult.FrameStats[] stats =
                new SequencePaletteResult.FrameStats[frames.size()];

        for (int f = 0; f < frames.size(); f++) {
            SequenceFrame frame = frames.get(f);
            int[] pixels = frame.argbPixels();
            Bitmap bitmap = new Bitmap(frame.getWidth(), frame.getHeight());
            byte[] buffer = bitmap.getInternalBuffer();
            int visible = 0;
            int transparent = 0;
            long sse = 0;
            long maxError = 0;
            for (int p = 0; p < pixels.length; p++) {
                int pixel = pixels[p];
                if (((pixel >>> 24) & 0xff) == 0) {
                    buffer[p] = (byte) transparentIndex;
                    transparent++;
                    continue;
                }
                int slot = slotByColor.get(pixel);
                buffer[p] = (byte) slot;
                visible++;
                long error = pixelError(pixel, slot);
                sse += error;
                if (error > maxError) {
                    maxError = error;
                }
            }
            bitmaps[f] = bitmap;
            stats[f] = new SequencePaletteResult.FrameStats(visible, transparent, sse, maxError);
        }

        List<SequencePaletteResult.SlotBinding> bindings =
                new ArrayList<SequencePaletteResult.SlotBinding>();
        boolean[] reservedSlotFlags = new boolean[budget.getSize()];
        for (int slot : reservedSlots) {
            reservedSlotFlags[slot] = true;
        }
        for (ColorInfo info : colorInfos.values()) {
            int slot = slotByColor.get(info.argb);
            bindings.add(new SequencePaletteResult.SlotBinding(slot, info.argb,
                    info.frameCount, info.pixelCount, reservedSlotFlags[slot]));
        }

        return new SequencePaletteResult(budget, bitmaps, transparentIndex, reservedSlots.clone(),
                bindings, stats);
    }

    private long pixelError(int argb, int slot) {
        int alpha = (argb >>> 24) & 0xff;
        int pr = premultiply((argb >> 16) & 0xff, alpha);
        int pg = premultiply((argb >> 8) & 0xff, alpha);
        int pb = premultiply(argb & 0xff, alpha);
        return premultipliedDistance(pr, pg, pb, alpha, slot);
    }
}
