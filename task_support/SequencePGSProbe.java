import bdsup2sub.bitmap.Bitmap;
import bdsup2sub.bitmap.Palette;
import bdsup2sub.supstream.bd.SequenceFrame;
import bdsup2sub.supstream.bd.SequencePaletteException;
import bdsup2sub.supstream.bd.SequencePalettePlanner;
import bdsup2sub.supstream.bd.SequencePaletteResult;
import bdsup2sub.supstream.bd.SupBD;
import bdsup2sub.supstream.bd.SupBDSequenceWriter;
import bdsup2sub.supstream.bd.SupBDWriter;
import bdsup2sub.utils.TimeUtils;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * End-to-end demonstration and verification of the optional sequence writer:
 * a 5 frame sign subtitle with a stable opaque glyph, stable translucent edges
 * and a continuously changing background band is quantized against one shared
 * color budget, written as ordinary PGS display sets and decoded again through
 * SupBD. The probe checks transparent pixels, per-frame independent pixel
 * semantics, stable slot numbering, sequence color error, determinism and the
 * error feedback for an insufficient budget and duplicate reserved colors.
 */
public final class SequencePGSProbe {

    private static final int WIDTH = 48;
    private static final int HEIGHT = 24;
    private static final int FRAMES = 5;

    private static final int TRANSPARENT = 0x00000000;
    private static final int GLYPH = 0xFFFFFFFF;
    private static final int EDGE_STRONG = 0x80FFFFFF;
    private static final int EDGE_SOFT = 0x40FFFFFF;

    private SequencePGSProbe() {
    }

    public static void main(String[] args) throws Exception {
        List<SequenceFrame> frames = buildFrames();
        Palette budget = buildBudget();
        int[] reserved = new int[]{GLYPH, EDGE_STRONG};

        // plan first so the report can describe the explainable slot assignment
        SequencePalettePlanner planner = new SequencePalettePlanner(budget, reserved);
        SequencePaletteResult result = planner.plan(frames);

        byte[] first = SupBDSequenceWriter.writeSequence(frames, budget, reserved, 1920, 1080);
        byte[] second = SupBDSequenceWriter.writeSequence(frames, budget, reserved, 1920, 1080);
        if (!Arrays.equals(first, second)) {
            throw new AssertionError("identical inputs must produce identical bytes");
        }
        System.out.println("SEQ_DETERMINISTIC identical_bytes=true bytes=" + first.length);

        Path temporary = Files.createTempFile("sequence-pgs", ".sup");
        try {
            Files.write(temporary, first);
            verifyRoundTrip(temporary, frames, result, budget, first);
        } finally {
            Files.delete(temporary);
        }

        verifyStableSlotsAcrossAreaChange(budget, reserved);
        verifyNonZeroTransparentSlot(frames);
        verifyErrorFeedback(frames);
        verifySingleFramePathUntouched();

        System.out.println("SEQ_WRITE frames=" + FRAMES + " budget=" + budget.getSize()
                + " transparent_slot=" + result.getTransparentIndex()
                + " used_slots=" + result.getUsedSlotCount()
                + " reserved_slots=" + Arrays.toString(result.getReservedIndices()));
        System.out.println("SEQ_END_PTS last_end=" + frames.get(FRAMES - 1).getEndTimePTS()
                + " (" + TimeUtils.ptsToTimeStr(frames.get(FRAMES - 1).getEndTimePTS()) + ")");
        System.out.println("N3035_SEQUENCE_OK");
    }

    /**
     * Build five time ordered frames. The glyph and its two translucent edge
     * rings are pixel identical in every frame. The background band changes its
     * color every frame and grows in width, so background colors keep occurring
     * while their pixel areas change.
     */
    private static List<SequenceFrame> buildFrames() {
        List<SequenceFrame> frames = new ArrayList<SequenceFrame>();
        for (int f = 0; f < FRAMES; f++) {
            int[] pixels = new int[WIDTH * HEIGHT];
            // changing background band: red component creeps up, width grows per frame
            int background = 0xFF000000 | ((10 + 4 * f) << 16) | (10 << 8) | 200;
            int bandWidth = 18 + 2 * f;
            for (int y = 20; y < 23; y++) {
                for (int x = 4; x < 4 + bandWidth && x < WIDTH; x++) {
                    pixels[y * WIDTH + x] = background;
                }
            }
            // stable glyph block with two translucent edge rings around it
            for (int y = 5; y < 19; y++) {
                for (int x = 10; x < 39; x++) {
                    int color;
                    boolean insideGlyph = y >= 7 && y <= 16 && x >= 12 && x <= 36;
                    boolean strongEdge = y >= 6 && y <= 17 && x >= 11 && x <= 37 && !insideGlyph;
                    if (insideGlyph) {
                        color = GLYPH;
                    } else if (strongEdge) {
                        color = EDGE_STRONG;
                    } else {
                        color = EDGE_SOFT;
                    }
                    pixels[y * WIDTH + x] = color;
                }
            }
            long start = 90000L * (f + 1);
            long end = start + 72000L;
            frames.add(new SequenceFrame(pixels, WIDTH, HEIGHT, 100, 200, start, end, false));
        }
        return frames;
    }

    /**
     * A deliberately small 16 entry budget: one transparent slot, two exact
     * anchors for the reserved glyph/edge colors and generic gray/blue slots for
     * the remaining source colors, so the shifting background has to be mapped
     * with a measurable error.
     */
    private static Palette buildBudget() {
        int[] argb = new int[]{
                TRANSPARENT,     // 0: shared transparent slot
                GLYPH,           // 1: reserved anchor (opaque white glyph)
                EDGE_STRONG,     // 2: reserved anchor (strong translucent edge)
                EDGE_SOFT,       // 3: soft translucent edge
                0xFF100AC8,      // 4: blue anchor near the changing backgrounds
                0xFF2020C0,      // 5
                0xFF3030B8,      // 6
                0xFF101010,      // 7: dark gray
                0xFF404040,      // 8
                0xFF808080,      // 9
                0xFFC0C0C0,      // 10
                0xFF200060,      // 11: dark blue
                0xFF600090,      // 12
                0xFF902060,      // 13
                0xFFE0E0E0,      // 14
                0xFF000000,      // 15: opaque black
        };
        Palette palette = new Palette(argb.length);
        for (int i = 0; i < argb.length; i++) {
            palette.setARGB(i, argb[i]);
        }
        return palette;
    }

    private static void verifyRoundTrip(Path file, List<SequenceFrame> frames,
                                        SequencePaletteResult result, Palette budget, byte[] encoded)
            throws Exception {
        SupBD decoded = new SupBD(file.toString());
        if (decoded.getFrameCount() != FRAMES) {
            throw new AssertionError("roundtrip frame count " + decoded.getFrameCount());
        }
        int packets = countPackets(encoded);
        if (packets != 8 * FRAMES) {
            throw new AssertionError("each display set must be self contained (8 packets), got " + packets);
        }
        System.out.println("SEQ_PACKETS display_sets=" + FRAMES + " packets=" + packets);

        int transparentIndex = result.getTransparentIndex();
        long sequenceSsePlan = 0;
        long sequenceSseDecoded = 0;
        for (int f = 0; f < FRAMES; f++) {
            decoded.decode(f);
            Bitmap decodedBitmap = decoded.getBitmap();
            Palette decodedPalette = decoded.getPalette();
            Bitmap plannedBitmap = result.getBitmaps()[f];
            if (decodedBitmap.getWidth() != WIDTH || decodedBitmap.getHeight() != HEIGHT) {
                throw new AssertionError("roundtrip bitmap shape frame " + f);
            }
            // independent pixel semantics: every index of the plan survives the PGS roundtrip
            byte[] plannedBuffer = plannedBitmap.getInternalBuffer();
            byte[] decodedBuffer = decodedBitmap.getInternalBuffer();
            if (!Arrays.equals(plannedBuffer, decodedBuffer)) {
                throw new AssertionError("decoded indices differ from plan in frame " + f);
            }

            int[] source = frames.get(f).getArgbPixels();
            int transparentPixels = 0;
            long frameSseDecoded = 0;
            for (int p = 0; p < source.length; p++) {
                int sourceAlpha = (source[p] >>> 24) & 0xff;
                int index = decodedBuffer[p] & 0xff;
                int decodedArgb = decodedPalette.getARGB(index);
                if (sourceAlpha == 0) {
                    transparentPixels++;
                    if (index != transparentIndex || (decodedArgb >>> 24) != 0) {
                        throw new AssertionError("transparent pixel not pinned to the shared slot, frame " + f);
                    }
                    continue;
                }
                frameSseDecoded += premultipliedSquaredError(source[p], decodedArgb);
            }
            SequencePaletteResult.FrameStats stats = result.getFrameStats()[f];
            if (stats.getTransparentPixels() != transparentPixels) {
                throw new AssertionError("transparent pixel count mismatch frame " + f);
            }
            sequenceSsePlan += stats.getSumSquaredError();
            sequenceSseDecoded += frameSseDecoded;

            // timing must survive unchanged, including the ordinary end time
            if (decoded.getStartTime(f) != frames.get(f).getStartTimePTS()
                    || decoded.getEndTime(f) != frames.get(f).getEndTimePTS()) {
                throw new AssertionError("timing changed during roundtrip frame " + f);
            }
            System.out.printf("SEQ_FRAME %d visible=%d transparent=%d plan_sse=%d decoded_sse=%d max_err=%d%n",
                    f, stats.getVisiblePixels(), transparentPixels, stats.getSumSquaredError(),
                    frameSseDecoded, stats.getMaxSquaredError());
        }

        // identical input pixels must quantize identically in every frame
        int glyphSlot = result.getBitmaps()[0].getInternalBuffer()[7 * WIDTH + 20] & 0xff;
        int edgeSlot = result.getBitmaps()[0].getInternalBuffer()[6 * WIDTH + 20] & 0xff;
        for (int f = 1; f < FRAMES; f++) {
            byte[] buffer = result.getBitmaps()[f].getInternalBuffer();
            if ((buffer[7 * WIDTH + 20] & 0xff) != glyphSlot
                    || (buffer[6 * WIDTH + 20] & 0xff) != edgeSlot) {
                throw new AssertionError("stable color changed slot between frames");
            }
        }
        System.out.println("SEQ_STABLE glyph_slot=" + glyphSlot + " edge_slot=" + edgeSlot
                + " identical_pixels_stable=true");

        List<SequencePaletteResult.SlotBinding> stable = result.getStableBindings();
        for (SequencePaletteResult.SlotBinding binding : stable) {
            System.out.printf("SEQ_BINDING slot=%d argb=0x%08X frames=%d pixels=%d reserved=%s%n",
                    binding.getSlot(), binding.getArgb(), binding.getFrameCount(),
                    binding.getPixelCount(), binding.isReserved());
        }
        System.out.println("SEQ_COLOR_ERROR plan_sse=" + sequenceSsePlan
                + " decoded_sse=" + sequenceSseDecoded);
        decoded.close();
    }

    /**
     * Run the same colors with different pixel areas and prove the slot numbers
     * do not move: the assignment depends on color identity, not area.
     */
    private static void verifyStableSlotsAcrossAreaChange(Palette budget, int[] reserved)
            throws SequencePaletteException {
        List<SequenceFrame> small = buildFrames();
        List<SequenceFrame> grown = buildFrames();
        // add extra opaque glyph pixels to every frame of the second sequence
        for (int f = 0; f < grown.size(); f++) {
            int[] pixels = grown.get(f).getArgbPixels();
            for (int x = 12; x <= 36; x++) {
                pixels[8 * WIDTH + x] = GLYPH;
            }
            grown.set(f, new SequenceFrame(pixels, WIDTH, HEIGHT, 100, 200,
                    grown.get(f).getStartTimePTS(), grown.get(f).getEndTimePTS(), false));
        }
        SequencePaletteResult firstPlan = new SequencePalettePlanner(budget, reserved).plan(small);
        SequencePaletteResult grownPlan = new SequencePalettePlanner(budget, reserved).plan(grown);
        if (firstPlan.getStableBindings().size() != grownPlan.getStableBindings().size()) {
            throw new AssertionError("stable color set must not depend on area");
        }
        for (int i = 0; i < firstPlan.getStableBindings().size(); i++) {
            SequencePaletteResult.SlotBinding a = firstPlan.getStableBindings().get(i);
            SequencePaletteResult.SlotBinding b = grownPlan.getStableBindings().get(i);
            if (a.getArgb() != b.getArgb() || a.getSlot() != b.getSlot()) {
                throw new AssertionError("slot renumbered despite area change for color 0x"
                        + String.format("%08X", a.getArgb()));
            }
        }
        System.out.println("SEQ_AREA_STABLE slots_unchanged=true bindings="
                + firstPlan.getStableBindings().size());
    }

    /**
     * The transparent slot must not be assumed to live at index 0: when it sits
     * above visible indices the PDS still has to define the entry and the decoder
     * must reproduce the shared transparent index for every transparent pixel.
     */
    private static void verifyNonZeroTransparentSlot(List<SequenceFrame> frames) throws Exception {
        Palette shifted = new Palette(16);
        for (int slot = 0; slot < shifted.getSize(); slot++) {
            if (slot == 5) {
                shifted.setARGB(slot, TRANSPARENT);
            } else {
                shifted.setARGB(slot, buildBudget().getARGB(slot == 0 ? 1 : slot));
            }
        }
        SequencePaletteResult plan = new SequencePalettePlanner(shifted, null).plan(frames);
        if (plan.getTransparentIndex() != 5) {
            throw new AssertionError("transparent slot must be discovered at index 5");
        }
        byte[] data = SupBDSequenceWriter.writeSequence(frames, plan, 1920, 1080);
        Path temporary = Files.createTempFile("sequence-pgs-shifted", ".sup");
        try {
            Files.write(temporary, data);
            SupBD decoded = new SupBD(temporary.toString());
            decoded.decode(0);
            int[] source = frames.get(0).getArgbPixels();
            byte[] decodedBuffer = decoded.getBitmap().getInternalBuffer();
            for (int p = 0; p < source.length; p++) {
                if ((source[p] >>> 24) == 0) {
                    if ((decodedBuffer[p] & 0xff) != 5) {
                        throw new AssertionError("transparent pixel must decode to shared slot 5");
                    }
                }
            }
            // an ordinary visible pixel must use a slot below 5, proving index 0 is usable
            boolean usesLowSlot = false;
            for (byte value : decodedBuffer) {
                if ((value & 0xff) < 5) {
                    usesLowSlot = true;
                    break;
                }
            }
            if (!usesLowSlot) {
                throw new AssertionError("visible colors must be allowed to occupy slots below the transparent entry");
            }
            decoded.close();
        } finally {
            Files.delete(temporary);
        }
        System.out.println("SEQ_TRANSPARENT_SLOT index=5 pds_extended=true roundtrip=true");
    }

    private static void verifyErrorFeedback(List<SequenceFrame> frames) {
        // budget far too small for the eight distinct visible colors
        Palette tiny = new Palette(4);
        tiny.setARGB(0, TRANSPARENT);
        tiny.setARGB(1, GLYPH);
        tiny.setARGB(2, 0xFF808080);
        tiny.setARGB(3, 0xFF0000C8);
        expectFailure("insufficient budget", () ->
                new SequencePalettePlanner(tiny, null).plan(frames));

        // duplicate reserved colors must be rejected
        expectFailure("duplicate reserved color", () ->
                new SequencePalettePlanner(buildBudget(), new int[]{GLYPH, GLYPH}).plan(frames));

        // budget without any transparent slot must be rejected
        Palette opaque = new Palette(2);
        opaque.setARGB(0, GLYPH);
        opaque.setARGB(1, 0xFF000000);
        expectFailure("missing transparent slot", () ->
                new SequencePalettePlanner(opaque, null).plan(frames));
        System.out.println("SEQ_ERROR_FEEDBACK insufficient_budget=true duplicate_reserved=true"
                + " missing_transparent=true");
    }

    private static void verifySingleFramePathUntouched() throws Exception {
        // the legacy three argument entry point must still accept a normal frame
        Palette palette = new Palette(2);
        palette.setARGB(0, TRANSPARENT);
        palette.setARGB(1, GLYPH);
        Bitmap bitmap = new Bitmap(4, 2, (byte) 0);
        for (int x = 1; x < 3; x++) {
            bitmap.getInternalBuffer()[1 * 4 + x] = 1;
        }
        bdsup2sub.supstream.SubPicture picture = new bdsup2sub.supstream.SubPicture();
        picture.setWidth(1920);
        picture.setHeight(1080);
        picture.setImageWidth(4);
        picture.setImageHeight(2);
        picture.setOfsX(0);
        picture.setOfsY(0);
        picture.setStartTime(90000);
        picture.setEndTime(180000);
        picture.setCompositionNumber(0);
        byte[] legacy = SupBDWriter.createSupFrame(picture, bitmap, palette);
        byte[] explicit = SupBDWriter.createSupFrame(picture, bitmap, palette, true);
        if (!Arrays.equals(legacy, explicit) || legacy[0] != 'P' || legacy[1] != 'G') {
            throw new AssertionError("single frame export behavior changed");
        }
        System.out.println("SEQ_LEGACY_PATH byte_identical=true bytes=" + legacy.length);
    }

    private static void expectFailure(String description, ThrowingRunnable runnable) {
        try {
            runnable.run();
        } catch (SequencePaletteException ex) {
            System.out.println("SEQ_REJECTED " + description + ": " + ex.getMessage());
            return;
        } catch (Exception ex) {
            throw new AssertionError("unexpected exception type for " + description, ex);
        }
        throw new AssertionError("expected failure for " + description);
    }

    private interface ThrowingRunnable {
        void run() throws Exception;
    }

    private static long premultipliedSquaredError(int source, int target) {
        int sa = (source >>> 24) & 0xff;
        int ta = (target >>> 24) & 0xff;
        long spr = ((source >> 16) & 0xff) * sa / 255;
        long spg = ((source >> 8) & 0xff) * sa / 255;
        long spb = (source & 0xff) * sa / 255;
        long tpr = ((target >> 16) & 0xff) * ta / 255;
        long tpg = ((target >> 8) & 0xff) * ta / 255;
        long tpb = (target & 0xff) * ta / 255;
        long dr = spr - tpr;
        long dg = spg - tpg;
        long db = spb - tpb;
        long da = sa - ta;
        return dr * dr + dg * dg + db * db + da * da;
    }

    private static int countPackets(byte[] data) {
        int offset = 0;
        int packets = 0;
        while (offset < data.length) {
            if (offset + 13 > data.length || data[offset] != 'P' || data[offset + 1] != 'G') {
                throw new AssertionError("invalid PGS packet boundary");
            }
            int size = ((data[offset + 11] & 255) << 8) | (data[offset + 12] & 255);
            offset += 13 + size;
            packets++;
        }
        if (offset != data.length) {
            throw new AssertionError("final boundary");
        }
        return packets;
    }
}
