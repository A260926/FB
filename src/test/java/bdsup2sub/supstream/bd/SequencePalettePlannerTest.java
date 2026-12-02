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
import org.junit.Test;

import java.io.File;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.junit.Assert.fail;

public class SequencePalettePlannerTest {

    private static final int W = 8;
    private static final int H = 4;
    private static final int TRANSPARENT = 0x00000000;
    private static final int WHITE = 0xFFFFFFFF;
    private static final int EDGE = 0x80FFFFFF;

    private Palette budget16() {
        int[] argb = new int[]{
                TRANSPARENT, WHITE, EDGE, 0x40FFFFFF,
                0xFF100AC8, 0xFF2020C0, 0xFF3030B8, 0xFF101010,
                0xFF404040, 0xFF808080, 0xFFC0C0C0, 0xFF200060,
                0xFF600090, 0xFF902060, 0xFFE0E0E0, 0xFF000000,
        };
        Palette palette = new Palette(argb.length);
        for (int i = 0; i < argb.length; i++) {
            palette.setARGB(i, argb[i]);
        }
        return palette;
    }

    private SequenceFrame frame(int background, int glyphPixels, long start) {
        int[] pixels = new int[W * H];
        for (int x = 0; x < W; x++) {
            pixels[1 * W + x] = background;
        }
        for (int i = 0; i < glyphPixels && i < W; i++) {
            pixels[2 * W + i] = WHITE;
            pixels[3 * W + i] = EDGE;
        }
        return new SequenceFrame(pixels, W, H, 0, 0, start, start + 45000, false);
    }

    private List<SequenceFrame> frames() {
        List<SequenceFrame> frames = new ArrayList<SequenceFrame>();
        frames.add(frame(0xFF100AC8, 4, 90000));
        frames.add(frame(0xFF2010C8, 6, 180000)); // wider glyph area and shifted background
        frames.add(frame(0xFF3018C8, 5, 270000));
        return frames;
    }
    @Test
    public void shouldPinAllTransparentPixelsToTheSameSlot() throws Exception {
        SequencePaletteResult result = new SequencePalettePlanner(budget16(), null).plan(frames());
        int transparentIndex = result.getTransparentIndex();
        assertEquals(0, result.getPalette().getAlpha(transparentIndex));
        for (int f = 0; f < result.getBitmaps().length; f++) {
            byte[] buffer = result.getBitmaps()[f].getInternalBuffer();
            int[] source = frames().get(f).getArgbPixels();
            for (int p = 0; p < source.length; p++) {
                if ((source[p] >>> 24) == 0) {
                    assertEquals(transparentIndex, buffer[p] & 0xff);
                }
            }
        }
    }

    @Test
    public void shouldQuantizeIdenticalPixelsIdenticallyAcrossFrames() throws Exception {
        SequencePaletteResult result = new SequencePalettePlanner(budget16(), null).plan(frames());
        // the white glyph pixel at column 0 exists in every frame and must keep its index
        int first = result.getBitmaps()[0].getInternalBuffer()[2 * W] & 0xff;
        for (int f = 1; f < frames().size(); f++) {
            assertEquals(first, result.getBitmaps()[f].getInternalBuffer()[2 * W] & 0xff);
        }
        // same for the translucent edge
        int edge = result.getBitmaps()[0].getInternalBuffer()[3 * W] & 0xff;
        for (int f = 1; f < frames().size(); f++) {
            assertEquals(edge, result.getBitmaps()[f].getInternalBuffer()[3 * W] & 0xff);
        }
    }

    @Test
    public void shouldNotRenumberStableSlotsWhenAreaChanges() throws Exception {
        Palette budget = budget16();
        SequencePaletteResult small = new SequencePalettePlanner(budget, null).plan(frames());
        List<SequenceFrame> grown = frames();
        for (int f = 0; f < grown.size(); f++) {
            int[] pixels = grown.get(f).getArgbPixels();
            for (int x = 0; x < W; x++) {
                pixels[2 * W + x] = WHITE;
            }
            grown.set(f, new SequenceFrame(pixels, W, H, 0, 0,
                    grown.get(f).getStartTimePTS(), grown.get(f).getEndTimePTS(), false));
        }
        SequencePaletteResult large = new SequencePalettePlanner(budget, null).plan(grown);
        assertEquals(small.getStableBindings().size(), large.getStableBindings().size());
        for (int i = 0; i < small.getStableBindings().size(); i++) {
            assertEquals(small.getStableBindings().get(i).getArgb(),
                    large.getStableBindings().get(i).getArgb());
            assertEquals(small.getStableBindings().get(i).getSlot(),
                    large.getStableBindings().get(i).getSlot());
        }
    }

    @Test
    public void shouldRejectAnInsufficientBudget() {
        Palette tiny = new Palette(3);
        tiny.setARGB(0, TRANSPARENT);
        tiny.setARGB(1, WHITE);
        tiny.setARGB(2, 0xFF808080);
        try {
            new SequencePalettePlanner(tiny, null).plan(frames());
            fail("expected SequencePaletteException");
        } catch (SequencePaletteException ex) {
            assertTrue(ex.getMessage().contains("insufficient"));
        }
    }

    @Test
    public void shouldRejectDuplicateReservedColors() {
        try {
            new SequencePalettePlanner(budget16(), new int[]{WHITE, WHITE}).plan(frames());
            fail("expected SequencePaletteException");
        } catch (SequencePaletteException ex) {
            assertTrue(ex.getMessage().contains("Duplicate reserved color"));
        }
    }

    @Test
    public void shouldRejectBudgetWithoutTransparentSlot() {
        Palette opaque = new Palette(2);
        opaque.setARGB(0, WHITE);
        opaque.setARGB(1, 0xFF000000);
        try {
            new SequencePalettePlanner(opaque, null).plan(frames());
            fail("expected SequencePaletteException");
        } catch (SequencePaletteException ex) {
            assertTrue(ex.getMessage().contains("transparent"));
        }
    }

    @Test
    public void shouldPinReservedColorsToFixedSlots() throws Exception {
        SequencePaletteResult result =
                new SequencePalettePlanner(budget16(), new int[]{WHITE, EDGE}).plan(frames());
        assertArrayEquals(new int[]{1, 2}, result.getReservedIndices());
        for (SequencePaletteResult.SlotBinding binding : result.getSlotBindings()) {
            if (binding.getArgb() == WHITE || binding.getArgb() == EDGE) {
                assertTrue(binding.isReserved());
            }
        }
    }

    @Test
    public void shouldGiveTransparentPixelsNoErrorWeight() throws Exception {
        List<SequenceFrame> base = frames();
        SequencePaletteResult withTransparent = new SequencePalettePlanner(budget16(), null).plan(base);

        // fill the previously transparent pixels with an already used color: visible SSE of the
        // existing pixels must stay unchanged, only transparent accounting changes
        List<SequenceFrame> filled = new ArrayList<SequenceFrame>();
        for (SequenceFrame frame : base) {
            int[] pixels = frame.getArgbPixels();
            for (int p = 0; p < pixels.length; p++) {
                if ((pixels[p] >>> 24) == 0) {
                    pixels[p] = WHITE;
                }
            }
            filled.add(new SequenceFrame(pixels, W, H, 0, 0,
                    frame.getStartTimePTS(), frame.getEndTimePTS(), false));
        }
        SequencePaletteResult filledResult = new SequencePalettePlanner(budget16(), null).plan(filled);
        for (int f = 0; f < base.size(); f++) {
            assertEquals(0, withTransparent.getFrameStats()[f].getTransparentPixels()
                    - countTransparent(base.get(f)));
            assertEquals(0, filledResult.getFrameStats()[f].getTransparentPixels());
        }
    }

    @Test
    public void shouldProduceDeterministicBytes() throws Exception {
        List<SequenceFrame> frames = frames();
        byte[] first = SupBDSequenceWriter.writeSequence(frames, budget16(), new int[]{WHITE}, 1920, 1080);
        byte[] second = SupBDSequenceWriter.writeSequence(frames, budget16(), new int[]{WHITE}, 1920, 1080);
        assertArrayEquals(first, second);
    }

    @Test
    public void shouldWriteSelfContainedDisplaySetsThatDecodeAgain() throws Exception {
        List<SequenceFrame> frames = frames();
        byte[] data = SupBDSequenceWriter.writeSequence(frames, budget16(), null, 1920, 1080);
        File file = File.createTempFile("sequence-planner", ".sup");
        try {
            Files.write(file.toPath(), data);
            SupBD decoded = new SupBD(file.getAbsolutePath());
            assertEquals(frames.size(), decoded.getFrameCount());
            for (int f = 0; f < frames.size(); f++) {
                decoded.decode(f);
                Bitmap bitmap = decoded.getBitmap();
                assertEquals(W, bitmap.getWidth());
                assertEquals(H, bitmap.getHeight());
                assertEquals(frames.get(f).getStartTimePTS(), decoded.getStartTime(f));
                assertEquals(frames.get(f).getEndTimePTS(), decoded.getEndTime(f));
                assertTrue(java.util.Arrays.stream(bitmap.toARGB(decoded.getPalette()))
                        .anyMatch(pixel -> (pixel >>> 24) != 0));
            }
            decoded.close();
        } finally {
            Files.delete(file.toPath());
        }
    }

    @Test
    public void shouldNotRequantizeAFullBudgetWithANonTransparentLastSlot() throws Exception {
        // 256 entries, transparent slot at 254 while slot 255 stays opaque: the legacy
        // single frame writer would re-quantize this, the sequence path must not
        Palette full = new Palette(256);
        for (int slot = 0; slot < 256; slot++) {
            int gray = slot == 255 ? 0x808080 : (slot * 255) / 256;
            full.setARGB(slot, 0xFF000000 | (gray << 16) | (gray << 8) | gray);
        }
        full.setARGB(254, TRANSPARENT);

        List<SequenceFrame> frames = frames();
        SequencePaletteResult result = new SequencePalettePlanner(full, null).plan(frames);
        byte[] data = SupBDSequenceWriter.writeSequence(frames, result, 1920, 1080);

        File file = File.createTempFile("sequence-full-budget", ".sup");
        try {
            Files.write(file.toPath(), data);
            SupBD decoded = new SupBD(file.getAbsolutePath());
            decoded.decode(0);
            byte[] planned = result.getBitmaps()[0].getInternalBuffer();
            byte[] actual = decoded.getBitmap().getInternalBuffer();
            assertArrayEquals(planned, actual);
            decoded.close();
        } finally {
            Files.delete(file.toPath());
        }
    }

    @Test
    public void shouldKeepLegacySingleFrameExportCallable() {
        Palette palette = new Palette(2);
        palette.setARGB(0, TRANSPARENT);
        palette.setARGB(1, WHITE);
        Bitmap bitmap = new Bitmap(2, 1, (byte) 0);
        bitmap.getInternalBuffer()[1] = 1;
        bdsup2sub.supstream.SubPicture picture = new bdsup2sub.supstream.SubPicture();
        picture.setWidth(1920);
        picture.setHeight(1080);
        picture.setImageWidth(2);
        picture.setImageHeight(1);
        picture.setStartTime(90000);
        picture.setEndTime(180000);
        picture.setCompositionNumber(0);
        byte[] legacy = SupBDWriter.createSupFrame(picture, bitmap, palette);
        byte[] explicit = SupBDWriter.createSupFrame(picture, bitmap, palette, true);
        assertArrayEquals(legacy, explicit);
        assertFalse(legacy.length == 0);
    }

    private int countTransparent(SequenceFrame frame) {
        int count = 0;
        for (int pixel : frame.getArgbPixels()) {
            if ((pixel >>> 24) == 0) {
                count++;
            }
        }
        return count;
    }
}
