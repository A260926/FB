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

import bdsup2sub.bitmap.Palette;
import bdsup2sub.supstream.SubPicture;

import java.io.ByteArrayOutputStream;
import java.util.List;

/**
 * Optional sequence export path for BD-SUP: a time ordered run of RGBA caption
 * frames is quantized against one shared color budget via
 * {@link SequencePalettePlanner} and then written as ordinary, self contained
 * display sets through the existing {@link SupBDWriter}.
 * <p>
 * Every display set still carries its own full palette definition (PDS), window
 * (WDS), picture object (ODS) and start/end composition (PCS), so any standard
 * PGS decoder can read the output without extra dependencies. The only difference
 * to the single frame path is that palette slot numbers are coordinated across
 * the sequence instead of being re-invented per frame.
 */
public final class SupBDSequenceWriter {

    private SupBDSequenceWriter() {
    }

    /**
     * Plan the shared palette and write the whole sequence.
     *
     * @param frames        time ordered RGBA caption frames
     * @param budget        shared color budget (at most 256 entries, incl. a transparent slot)
     * @param reservedArgb  ARGB colors that must keep pinned slots, may be null/empty
     * @param screenWidth   composition video width
     * @param screenHeight  composition video height
     * @return concatenated PGS packets of all display sets
     * @throws SequencePaletteException if the budget is too small or reservations conflict
     */
    public static byte[] writeSequence(List<SequenceFrame> frames, Palette budget, int[] reservedArgb,
                                       int screenWidth, int screenHeight) throws SequencePaletteException {
        SequencePalettePlanner planner = new SequencePalettePlanner(budget, reservedArgb);
        SequencePaletteResult result = planner.plan(frames);
        return writeSequence(frames, result, screenWidth, screenHeight);
    }

    /**
     * Write a sequence from an existing plan, e.g. when the caller wants to inspect
     * {@link SequencePaletteResult} before writing.
     */
    public static byte[] writeSequence(List<SequenceFrame> frames, SequencePaletteResult result,
                                       int screenWidth, int screenHeight) throws SequencePaletteException {
        if (frames == null || frames.isEmpty()) {
            throw new IllegalArgumentException("At least one frame is required for a sequence.");
        }
        if (result == null) {
            throw new IllegalArgumentException("Palette plan must not be null.");
        }
        if (frames.size() != result.getBitmaps().length) {
            throw new IllegalArgumentException("Frame count does not match the palette plan.");
        }
        if (screenWidth <= 0 || screenHeight <= 0) {
            throw new IllegalArgumentException("Illegal screen dimension " + screenWidth + "x" + screenHeight);
        }

        ByteArrayOutputStream output = new ByteArrayOutputStream();
        for (int i = 0; i < frames.size(); i++) {
            SequenceFrame frame = frames.get(i);
            if (frame.getWidth() != result.getBitmaps()[i].getWidth()
                    || frame.getHeight() != result.getBitmaps()[i].getHeight()) {
                throw new IllegalArgumentException("Bitmap shape mismatch for frame " + i + ".");
            }
            SubPicture picture = new SubPicture();
            picture.setWidth(screenWidth);
            picture.setHeight(screenHeight);
            picture.setImageWidth(frame.getWidth());
            picture.setImageHeight(frame.getHeight());
            picture.setOfsX(frame.getXOffset());
            picture.setOfsY(frame.getYOffset());
            picture.setStartTime(frame.getStartTimePTS());
            picture.setEndTime(frame.getEndTimePTS());
            picture.setForced(frame.isForced());
            // even numbers for the start composition, the end composition uses number + 1
            picture.setCompositionNumber(i * 2);

            byte[] packet = SupBDWriter.createSupFrame(picture, result.getBitmaps()[i],
                    result.getPalette(), false);
            output.write(packet, 0, packet.length);
        }
        return output.toByteArray();
    }
}
