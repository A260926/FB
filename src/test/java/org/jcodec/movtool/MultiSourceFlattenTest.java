package org.jcodec.movtool;

import static task_support.Check.check;

import java.io.File;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

import org.jcodec.common.io.FileChannelWrapper;
import org.jcodec.common.io.NIOUtils;
import org.jcodec.common.model.Packet;
import org.jcodec.common.model.Size;
import org.jcodec.containers.mp4.BoxFactory;
import org.jcodec.containers.mp4.BoxUtil;
import org.jcodec.containers.mp4.Brand;
import org.jcodec.containers.mp4.Chunk;
import org.jcodec.containers.mp4.ChunkReader;
import org.jcodec.containers.mp4.DataBoxes;
import org.jcodec.containers.mp4.MP4Util;
import org.jcodec.containers.mp4.MP4Util.Atom;
import org.jcodec.containers.mp4.MP4Util.Movie;
import org.jcodec.containers.mp4.boxes.AliasBox;
import org.jcodec.containers.mp4.boxes.AudioSampleEntry;
import org.jcodec.containers.mp4.boxes.Box;
import org.jcodec.containers.mp4.boxes.ChunkOffsets64Box;
import org.jcodec.containers.mp4.boxes.CompositionOffsetsBox;
import org.jcodec.containers.mp4.boxes.DataInfoBox;
import org.jcodec.containers.mp4.boxes.DataRefBox;
import org.jcodec.containers.mp4.boxes.Edit;
import org.jcodec.containers.mp4.boxes.FullBox;
import org.jcodec.containers.mp4.boxes.HandlerBox;
import org.jcodec.containers.mp4.boxes.Header;
import org.jcodec.containers.mp4.boxes.MediaBox;
import org.jcodec.containers.mp4.boxes.MediaHeaderBox;
import org.jcodec.containers.mp4.boxes.MediaInfoBox;
import org.jcodec.containers.mp4.boxes.MovieBox;
import org.jcodec.containers.mp4.boxes.MovieHeaderBox;
import org.jcodec.containers.mp4.boxes.NodeBox;
import org.jcodec.containers.mp4.boxes.SampleDescriptionBox;
import org.jcodec.containers.mp4.boxes.SampleEntry;
import org.jcodec.containers.mp4.boxes.SampleSizesBox;
import org.jcodec.containers.mp4.boxes.SampleToChunkBox;
import org.jcodec.containers.mp4.boxes.SampleToChunkBox.SampleToChunkEntry;
import org.jcodec.containers.mp4.boxes.SoundMediaHeaderBox;
import org.jcodec.containers.mp4.boxes.SyncSamplesBox;
import org.jcodec.containers.mp4.boxes.TimeToSampleBox;
import org.jcodec.containers.mp4.boxes.TimeToSampleBox.TimeToSampleEntry;
import org.jcodec.containers.mp4.boxes.TrackHeaderBox;
import org.jcodec.containers.mp4.boxes.TrakBox;
import org.jcodec.containers.mp4.boxes.UrlBox;
import org.jcodec.containers.mp4.boxes.VideoMediaHeaderBox;
import org.jcodec.containers.mp4.boxes.VideoSampleEntry;
import org.jcodec.containers.mp4.demuxer.MP4Demuxer;
import org.jcodec.containers.mp4.demuxer.MP4DemuxerTrack;
import org.jcodec.platform.Platform;

/**
 * End to end checks for multi-source flattening. The fixtures are small MP4
 * files built only from JCodec box structures and the Java standard library:
 * two tracks may reference several local files through multiple dref entries
 * and sample descriptions. Distinct sources place different bytes at the very
 * same absolute offsets, so reading the wrong source is detected immediately.
 */
public class MultiSourceFlattenTest {

    private static final int TIMESCALE = 1000;
    private static final int[] MATRIX = new int[] { 0x10000, 0, 0, 0, 0x10000, 0, 0, 0, 0x40000000 };
    private static final int PAYLOAD = 4;
    private static final int CHUNK_STRIDE = 512;

    static byte[] payload(int source, int track, int sample) {
        return new byte[] { (byte) ('A' + source), (byte) ('a' + track), (byte) ('0' + sample),
                (byte) (source * 11 + track * 7 + sample) };
    }

    static final class SourceFile {
        final File file;
        final int id;

        SourceFile(File dir, int id) {
            this.id = id;
            this.file = new File(dir, "source-" + id + ".mp4");
        }

        void writeAll(Fixture fx) throws IOException {
            try (FileChannelWrapper ch = NIOUtils.writableChannel(file)) {
                ByteBuffer ftyp = ByteBuffer.allocate(32);
                Brand.MP4.getFileTypeBox().write(ftyp);
                ((java.nio.Buffer) ftyp).flip();
                ch.write(ftyp);
                for (TrackSpec t : fx.tracks) {
                    for (int s = 0; s < t.sampleOffsets.size(); s++) {
                        ch.setPosition(t.sampleOffsets.get(s));
                        ch.write(ByteBuffer.wrap(payload(id, t.track, s)));
                    }
                }
            }
        }
    }

    /** One planned chunk: the samples it contains and the stsd entry/source. */
    static final class ChunkSpec {
        final int source;
        final int entry;
        final int[] samples;

        ChunkSpec(int source, int entry, int[] samples) {
            this.source = source;
            this.entry = entry;
            this.samples = samples;
        }
    }

    static final class TrackSpec {
        final int track;
        final boolean video;
        final List<ChunkSpec> chunks = new ArrayList<ChunkSpec>();
        final List<Integer> sampleSizes = new ArrayList<Integer>();
        final List<Integer> sampleDurs = new ArrayList<Integer>();
        final List<Long> sampleOffsets = new ArrayList<Long>();
        final List<Integer> sampleSource = new ArrayList<Integer>();
        final List<Integer> sampleEntry = new ArrayList<Integer>();

        TrackSpec(int track, boolean video) {
            this.track = track;
            this.video = video;
        }
    }

    static final class Fixture {
        final File dir;
        final List<SourceFile> sources = new ArrayList<SourceFile>();
        final List<TrackSpec> tracks = new ArrayList<TrackSpec>();
        File refMovie;

        Fixture(File dir) {
            this.dir = dir;
        }
    }

    // ------------------------------------------------------------------
    // Fixture construction
    // ------------------------------------------------------------------

    static SourceFile source(Fixture fx, int id) {
        SourceFile sf = new SourceFile(fx.dir, id);
        fx.sources.add(sf);
        return sf;
    }

    static TrackSpec track(Fixture fx, int track, boolean video) {
        TrackSpec spec = new TrackSpec(track, video);
        fx.tracks.add(spec);
        return spec;
    }

    static ChunkSpec chunk(TrackSpec spec, int source, int entry, int... samples) {
        ChunkSpec c = new ChunkSpec(source, entry, samples);
        spec.chunks.add(c);
        return c;
    }

    /**
     * Assigns contiguous byte ranges to every chunk (identical offsets in every
     * source file), writes the per-source payload files and the reference movie.
     */
    static void materialize(Fixture fx) throws IOException {
        for (TrackSpec t : fx.tracks) {
            int globalSample = 0;
            for (int chunkIndex = 0; chunkIndex < t.chunks.size(); chunkIndex++) {
                ChunkSpec cs = t.chunks.get(chunkIndex);
                long cursor = chunkBase(t.track, chunkIndex);
                for (int s : cs.samples) {
                    t.sampleOffsets.add(cursor);
                    t.sampleSizes.add(PAYLOAD);
                    t.sampleDurs.add(durationOf(globalSample));
                    t.sampleSource.add(cs.source);
                    t.sampleEntry.add(cs.entry);
                    cursor += PAYLOAD;
                    globalSample++;
                }
            }
        }
        for (SourceFile sf : fx.sources)
            sf.writeAll(fx);
        fx.refMovie = writeRefMovie(fx);
    }

    private static long chunkBase(int track, int chunkIndex) {
        return 64 + track * 4096L + chunkIndex * CHUNK_STRIDE;
    }

    private static int durationOf(int sample) {
        return 200 + sample * 10;
    }

    private static File writeRefMovie(Fixture fx) throws IOException {
        MovieBox moov = MovieBox.createMovieBox();
        MovieHeaderBox mvhd = MovieHeaderBox.createMovieHeaderBox(TIMESCALE, 4000, 1.0f, 1.0f, 0, 0, MATRIX,
                fx.tracks.size() + 1);
        moov.add(mvhd);
        for (TrackSpec spec : fx.tracks)
            moov.add(buildTrak(fx, spec));

        File ref = new File(fx.dir, "reference.mp4");
        try (FileChannelWrapper ch = NIOUtils.writableChannel(ref)) {
            MP4Util.writeFullMovie(ch, new Movie(Brand.MP4.getFileTypeBox(), moov));
        }
        return ref;
    }

    private static TrakBox buildTrak(Fixture fx, TrackSpec spec) throws IOException {
        TrakBox trak = TrakBox.createTrakBox();
        int totalDur = 0;
        for (int d : spec.sampleDurs)
            totalDur += d;
        int sampleCount = spec.sampleDurs.size();

        TrackHeaderBox tkhd = TrackHeaderBox.createTrackHeaderBox(spec.track + 1, totalDur, spec.video ? 16 : 0,
                spec.video ? 16 : 0, 0, 0, spec.video ? 0 : 1.0f, (short) 0, 0, MATRIX);
        tkhd.setFlags(0xf);
        trak.add(tkhd);

        MediaBox mdia = MediaBox.createMediaBox();
        mdia.add(MediaHeaderBox.createMediaHeaderBox(TIMESCALE, totalDur, 0, 0, 0, 0));
        mdia.add(HandlerBox.createHandlerBox("mhlr", spec.video ? "vide" : "soun", "appl", 0, 0));
        MediaInfoBox minf = MediaInfoBox.createMediaInfoBox();
        if (spec.video) {
            VideoMediaHeaderBox vmhd = VideoMediaHeaderBox.createVideoMediaHeaderBox(0, 0, 0, 0);
            vmhd.setFlags(1);
            minf.add(vmhd);
        } else {
            SoundMediaHeaderBox smhd = SoundMediaHeaderBox.createSoundMediaHeaderBox();
            smhd.setFlags(1);
            minf.add(smhd);
        }
        minf.add(HandlerBox.createHandlerBox("dhlr", "url ", "appl", 0, 0));
        DataInfoBox dinf = DataInfoBox.createDataInfoBox();
        minf.add(dinf);
        DataRefBox dref = DataRefBox.createDataRefBox();
        dinf.add(dref);
        for (SourceFile sf : fx.sources)
            dref.add(UrlBox.createUrlBox("file://" + sf.file.getCanonicalPath()));
        mdia.add(minf);
        trak.add(mdia);

        NodeBox stbl = new NodeBox(new Header("stbl"));
        minf.add(stbl);

        SampleDescriptionBox stsd = SampleDescriptionBox.createSampleDescriptionBox(new SampleEntry[0]);
        for (int i = 0; i < fx.sources.size(); i++)
            stsd.add(spec.video ? newVideoEntry(i + 1) : newAudioEntry(i + 1));
        stbl.add(stsd);

        List<SampleToChunkEntry> s2c = new ArrayList<SampleToChunkEntry>();
        long[] offsets = new long[spec.chunks.size()];
        List<Integer> sizes = new ArrayList<Integer>();
        int globalSample = 0;
        for (int c = 0; c < spec.chunks.size(); c++) {
            ChunkSpec cs = spec.chunks.get(c);
            s2c.add(new SampleToChunkEntry(c + 1, cs.samples.length, cs.entry));
            offsets[c] = spec.sampleOffsets.get(globalSample);
            for (int ignored : cs.samples) {
                sizes.add(spec.sampleSizes.get(globalSample));
                globalSample++;
            }
        }
        stbl.add(SampleToChunkBox.createSampleToChunkBox(s2c.toArray(new SampleToChunkEntry[0])));
        stbl.add(SampleSizesBox.createSampleSizesBox2(toInts(sizes)));

        List<TimeToSampleEntry> tts = new ArrayList<TimeToSampleEntry>();
        int runDur = spec.sampleDurs.get(0);
        int runCount = 1;
        for (int i = 1; i < spec.sampleDurs.size(); i++) {
            if (spec.sampleDurs.get(i) == runDur) {
                runCount++;
            } else {
                tts.add(new TimeToSampleEntry(runCount, runDur));
                runDur = spec.sampleDurs.get(i);
                runCount = 1;
            }
        }
        tts.add(new TimeToSampleEntry(runCount, runDur));
        stbl.add(TimeToSampleBox.createTimeToSampleBox(tts.toArray(new TimeToSampleEntry[0])));
        stbl.add(ChunkOffsets64Box.createChunkOffsets64Box(offsets));

        List<Integer> sync = new ArrayList<Integer>();
        for (int i = 0; i < sampleCount; i++)
            if (i % 3 == 0)
                sync.add(i + 1);
        stbl.add(SyncSamplesBox.createSyncSamplesBox(toInts(sync)));

        List<CompositionOffsetsBox.Entry> ctts = new ArrayList<CompositionOffsetsBox.Entry>();
        for (int i = 0; i < sampleCount; i++)
            ctts.add(new CompositionOffsetsBox.Entry(1, i % 2 == 0 ? 0 : 7));
        stbl.add(CompositionOffsetsBox.createCompositionOffsetsBox(ctts.toArray(new CompositionOffsetsBox.Entry[0])));

        trak.setEdits(Arrays.asList(new Edit(totalDur, 0, 1.0f)));
        return trak;
    }

    private static AudioSampleEntry newAudioEntry(int drefInd) {
        AudioSampleEntry e = AudioSampleEntry.compressedAudioSampleEntry("mp4a", 1, 16, 1, TIMESCALE, 0, 0, 0);
        e.setDrefInd((short) drefInd);
        return e;
    }

    private static VideoSampleEntry newVideoEntry(int drefInd) {
        VideoSampleEntry e = VideoSampleEntry.videoSampleEntry("jpeg", new Size(16, 16), "jcodec");
        e.setDrefInd((short) drefInd);
        return e;
    }

    private static int[] toInts(List<Integer> list) {
        int[] out = new int[list.size()];
        for (int i = 0; i < out.length; i++)
            out[i] = list.get(i);
        return out;
    }

    // ------------------------------------------------------------------
    // Group 1: routing across multiple sources and sample descriptions
    // ------------------------------------------------------------------

    public static void route() throws Exception {
        File dir = newDir("route");
        Fixture fx = new Fixture(dir);
        source(fx, 0);
        source(fx, 1);

        TrackSpec t0 = track(fx, 0, false);
        // Description/source switches back and forth; middle chunk carries
        // three variable-position samples in one chunk.
        chunk(t0, 0, 1, 0, 1);
        chunk(t0, 1, 2, 2, 3, 4);
        chunk(t0, 0, 1, 5);
        TrackSpec t1 = track(fx, 1, true);
        // Second track shares both sources with the first one.
        chunk(t1, 1, 2, 0);
        chunk(t1, 0, 1, 1, 2);
        chunk(t1, 1, 2, 3, 4, 5);
        materialize(fx);

        File out = new File(dir, "flat.mp4");
        new Flatten().flatten(MP4Util.parseFullMovie(fx.refMovie), out);

        checkRawPayloads(fx, out);
        checkDemuxedTracks(fx, out);
        checkSelfContained(out);
        checkTimeAndSync(fx, out);
    }

    // ------------------------------------------------------------------
    // Group 2: on-top save keeps local chunks, appends external ones
    // ------------------------------------------------------------------

    public static void onTop() throws Exception {
        File dir = newDir("onTop");
        Fixture fx = new Fixture(dir);
        source(fx, 0);
        source(fx, 1);

        TrackSpec t0 = track(fx, 0, false);
        chunk(t0, 0, 1, 0, 1);
        chunk(t0, 1, 2, 2, 3);
        chunk(t0, 0, 1, 4, 5);
        TrackSpec t1 = track(fx, 1, false);
        chunk(t1, 1, 2, 0, 1);
        chunk(t1, 0, 1, 2);
        chunk(t1, 1, 2, 3, 4, 5);
        materialize(fx);

        File out = new File(dir, "ontop.mp4");
        long oldMoovOffset = writeOnTopBase(fx, out, 0);
        long sizeBefore = out.length();
        byte[] prefixBefore = readRange(out, 0, (int) sizeBefore);

        Movie movie = MP4Util.parseFullMovie(fx.refMovie);
        pointLocalDrefAtOutput(movie, out);
        new Flatten().flattenOnTop(movie, out);

        checkPrefixPreserved(prefixBefore, out, oldMoovOffset, sizeBefore);
        checkRawPayloads(fx, out);
        checkDemuxedTracks(fx, out);
        checkSelfContained(out);

        MovieBox rewritten = MP4Util.parseMovie(out);
        long[] co = rewritten.getTracks()[0].getCo64().getChunkOffsets();
        check(co[0] < sizeBefore, "first local chunk stays inside original prefix");
        check(co[2] < sizeBefore, "last local chunk stays inside original prefix");
        check(co[1] >= sizeBefore, "external chunk was appended after the prefix");

        checkAllLocalNoAppend(dir);
    }

    /**
     * Every chunk of both tracks already lives in the output file. With no
     * processor, flattenOnTop must not append a single payload byte, even though
     * the two sample descriptions (both routed at the output file) alternate.
     */
    private static void checkAllLocalNoAppend(File dir) throws Exception {
        Fixture fx = new Fixture(dir);
        source(fx, 0);
        source(fx, 1);
        TrackSpec t0 = track(fx, 0, false);
        chunk(t0, 0, 1, 0, 1);
        chunk(t0, 0, 2, 2, 3);
        chunk(t0, 0, 1, 4, 5);
        TrackSpec t1 = track(fx, 1, false);
        chunk(t1, 0, 2, 0, 1);
        chunk(t1, 0, 1, 2, 3);
        chunk(t1, 0, 2, 4, 5);
        materialize(fx);

        File allLocal = new File(dir, "all-local.mp4");
        long oldMoov = writeOnTopBase(fx, allLocal, 0);
        long sizeBefore = allLocal.length();

        Movie movie = MP4Util.parseFullMovie(fx.refMovie);
        pointAllDrefAtOutput(movie, allLocal);
        new Flatten().flattenOnTop(movie, allLocal);

        check(allLocal.length() >= sizeBefore, "file never shrinks below the original prefix");
        // The empty mdat placeholder was removed, so the only thing past the
        // original prefix is the new moov box.
        byte[] tailHead = readRange(allLocal, (int) sizeBefore, 8);
        check(new String(Arrays.copyOfRange(tailHead, 4, 8), Platform.UTF_8).equals("moov"),
                "all-local save appends only the new moov");
        // Growth is the new moov minus the old moov turned into free; no mdat
        // payload was appended.
        MovieBox moov = MP4Util.parseMovie(allLocal);
        for (TrakBox t : moov.getTracks()) {
            long[] localCo = t.getCo64().getChunkOffsets();
            for (long o : localCo)
                check(o < sizeBefore, "fully local chunk keeps its original address");
        }
        try (FileChannelWrapper ch = NIOUtils.readableChannel(allLocal)) {
            for (Atom atom : MP4Util.getRootAtoms(ch)) {
                boolean insideOriginalPrefix = atom.getOffset() < sizeBefore;
                check(insideOriginalPrefix || !"mdat".equals(atom.getHeader().getFourcc()),
                        "no new mdat appended for an all-local save");
            }
            check(oldMoov == findFreeOffset(ch, oldMoov), "old moov is now a free atom");
        }
        checkDemuxedTracks(fx, allLocal);
    }

    private static long findFreeOffset(FileChannelWrapper ch, long expected) throws IOException {
        for (Atom atom : MP4Util.getRootAtoms(ch)) {
            if (atom.getOffset() == expected && "free".equals(atom.getHeader().getFourcc()))
                return atom.getOffset();
        }
        return -1;
    }

    // ------------------------------------------------------------------
    // Group 3: processors touch local and external samples exactly once
    // ------------------------------------------------------------------

    public static void processor() throws Exception {
        File dir = newDir("processor");
        Fixture fx = new Fixture(dir);
        source(fx, 0);
        source(fx, 1);

        TrackSpec t0 = track(fx, 0, false);
        chunk(t0, 0, 1, 0, 1);
        chunk(t0, 1, 2, 2, 3);
        chunk(t0, 0, 1, 4, 5);
        TrackSpec t1 = track(fx, 1, false);
        chunk(t1, 1, 2, 0, 1);
        chunk(t1, 0, 1, 2, 3);
        chunk(t1, 1, 2, 4, 5);
        materialize(fx);

        final List<String> calls = new ArrayList<String>();
        Flatten flatten = new Flatten();
        Movie movie = MP4Util.parseFullMovie(fx.refMovie);
        flatten.setSampleProcessor(movie.getMoov().getTracks()[0], new Flatten.SampleProcessor() {
            @Override
            public ByteBuffer processSample(ByteBuffer src, double pts, double duration) throws IOException {
                byte[] in = NIOUtils.toArray(src);
                calls.add("0:" + in[0] + ":" + in[2]);
                int extra = in[2] % 2 == 0 ? 2 : 0;
                ByteBuffer out = ByteBuffer.allocate(in.length + 1 + extra);
                out.put((byte) '#');
                out.put(in);
                out.put(new byte[extra]);
                ((java.nio.Buffer) out).flip();
                return out;
            }
        });

        File out = new File(dir, "processed.mp4");
        flatten.flatten(movie, out);

        TrackSpec spec0 = fx.tracks.get(0);
        check(calls.size() == spec0.sampleSizes.size(),
                "processor invoked once per sample, got " + calls.size());
        for (int i = 0; i < calls.size(); i++) {
            byte[] expected = payload(spec0.sampleSource.get(i), 0, i);
            check(("0:" + expected[0] + ":" + expected[2]).equals(calls.get(i)),
                    "processor source/order at sample " + i);
        }

        try (FileChannelWrapper ch = NIOUtils.readableChannel(out)) {
            MP4Demuxer demux = MP4Demuxer.createRawMP4Demuxer(ch);
            List<? extends org.jcodec.common.DemuxerTrack> dt = demux.getTracks();
            check(dt.size() == 2, "two tracks after processing");

            MP4DemuxerTrack processed = (MP4DemuxerTrack) dt.get(0);
            int idx = 0;
            Packet p;
            while ((p = processed.nextFrame()) != null) {
                byte[] got = NIOUtils.toArray(p.getData());
                byte[] orig = payload(spec0.sampleSource.get(idx), 0, idx);
                int expectedLen = orig.length + 1 + (idx % 2 == 0 ? 2 : 0);
                check(got.length == expectedLen, "processed size recorded at sample " + idx);
                check(got[0] == '#', "processed marker present");
                for (int k = 0; k < orig.length; k++)
                    check(got[k + 1] == orig[k], "processed body preserved at sample " + idx);
                idx++;
            }
            check(idx == spec0.sampleSizes.size(), "all processed samples appear once");

            MP4DemuxerTrack plain = (MP4DemuxerTrack) dt.get(1);
            TrackSpec spec1 = fx.tracks.get(1);
            idx = 0;
            while ((p = plain.nextFrame()) != null) {
                byte[] got = NIOUtils.toArray(p.getData());
                check(Arrays.equals(got, payload(spec1.sampleSource.get(idx), 1, idx)),
                        "unprocessed track keeps original bytes at sample " + idx);
                idx++;
            }
            check(idx == spec1.sampleSizes.size(), "all plain samples present");
        }
        checkSelfContained(out);
    }

    // ------------------------------------------------------------------
    // Group 4: rejection and legacy compatibility
    // ------------------------------------------------------------------

    public static void rejectCompat() throws Exception {
        File dir = newDir("reject");
        Fixture good = standardFixture(dir);
        materialize(good);

        Movie badEntry = MP4Util.parseFullMovie(good.refMovie);
        NodeBox stbl = badEntry.getMoov().getTracks()[0].getStbl();
        SampleToChunkBox stsc = NodeBox.findFirst(stbl, SampleToChunkBox.class, "stsc");
        SampleToChunkEntry[] broken = stsc.getSampleToChunk().clone();
        broken[0] = new SampleToChunkEntry(1, broken[0].getCount(), 99);
        stbl.replaceBox(SampleToChunkBox.createSampleToChunkBox(broken));
        expectReject(badEntry, new File(dir, "bad-entry.mp4"), "bad stsc entry index");

        Movie badDref = MP4Util.parseFullMovie(good.refMovie);
        badDref.getMoov().getTracks()[0].getSampleEntries()[0].setDrefInd((short) 42);
        expectReject(badDref, new File(dir, "bad-dref.mp4"), "bad data reference index");

        Movie badCount = MP4Util.parseFullMovie(good.refMovie);
        SampleSizesBox stsz = badCount.getMoov().getTracks()[0].getStsz();
        int[] fewer = Arrays.copyOf(stsz.getSizes(), stsz.getSizes().length - 1);
        badCount.getMoov().getTracks()[0].getStbl().replaceBox(SampleSizesBox.createSampleSizesBox2(fewer));
        expectReject(badCount, new File(dir, "bad-count.mp4"), "sample count mismatch");

        Movie trunc = MP4Util.parseFullMovie(good.refMovie);
        try (FileChannelWrapper ch = NIOUtils.rwChannel(good.sources.get(1).file)) {
            ch.truncate(ch.size() - 4);
        }
        expectReject(trunc, new File(dir, "truncated.mp4"), "truncated source range");

        Movie badScheme = MP4Util.parseFullMovie(good.refMovie);
        DataRefBox dref = NodeBox.findFirstPath(badScheme.getMoov().getTracks()[0], DataRefBox.class,
                Box.path("mdia.minf.dinf.dref"));
        dref.getBoxes().set(0, UrlBox.createUrlBox("http://example.com/media.mp4"));
        expectReject(badScheme, new File(dir, "bad-scheme.mp4"), "non-file reference rejected");

        // Legacy single-source AliasBox usage still flattens, all chunks from A.
        Fixture legacy = standardFixture(dir);
        materialize(legacy);
        Movie legacyMovie = MP4Util.parseFullMovie(legacy.refMovie);
        TrakBox trak = legacyMovie.getMoov().getTracks()[0];
        DataRefBox legacyDref = NodeBox.findFirstPath(trak, DataRefBox.class, Box.path("mdia.minf.dinf.dref"));
        legacyDref.getBoxes().clear();
        legacyDref.add(aliasTo(legacy.sources.get(0).file));
        for (SampleEntry e : trak.getSampleEntries())
            e.setDrefInd((short) 1);
        forceSingleEntry(trak, 1);
        File legacyOut = new File(dir, "legacy.mp4");
        new Flatten().flatten(legacyMovie, legacyOut);
        checkAllFromSource(legacy, legacyOut, 0);
        checkSelfContained(legacyOut);
    }

    // ------------------------------------------------------------------
    // Verification helpers
    // ------------------------------------------------------------------

    private static Fixture standardFixture(File dir) throws IOException {
        Fixture fx = new Fixture(dir);
        source(fx, 0);
        source(fx, 1);
        TrackSpec t0 = track(fx, 0, false);
        chunk(t0, 0, 1, 0, 1);
        chunk(t0, 1, 2, 2, 3);
        chunk(t0, 0, 1, 4, 5);
        TrackSpec t1 = track(fx, 1, false);
        chunk(t1, 1, 2, 0, 1);
        chunk(t1, 0, 1, 2, 3);
        chunk(t1, 1, 2, 4, 5);
        return fx;
    }

    /**
     * Builds an on-top base file: ftyp, an mdat physically containing the
     * local source's bytes at the chunk offsets, and the moov at the end.
     * Returns the offset of the moov atom.
     */
    private static long writeOnTopBase(Fixture fx, File out, int localSource) throws IOException {
        MovieBox moov = MP4Util.parseMovie(fx.refMovie);
        long maxEnd = 0;
        for (TrackSpec t : fx.tracks)
            maxEnd = Math.max(maxEnd, t.sampleOffsets.get(t.sampleOffsets.size() - 1) + PAYLOAD);

        try (FileChannelWrapper ch = NIOUtils.writableChannel(out)) {
            ByteBuffer ftyp = ByteBuffer.allocate(32);
            Brand.MP4.getFileTypeBox().write(ftyp);
            ((java.nio.Buffer) ftyp).flip();
            ch.write(ftyp);
            long mdatStart = ch.position(); // 32
            long bodyStart = mdatStart + 8;
            long mdatSize = 8 + (maxEnd - bodyStart);
            Header.createHeader("mdat", mdatSize).writeChannel(ch);
            byte[] zeros = new byte[(int) (maxEnd - bodyStart)];
            ch.write(ByteBuffer.wrap(zeros));
            for (TrackSpec t : fx.tracks) {
                for (int s = 0; s < t.sampleOffsets.size(); s++) {
                    ch.setPosition(t.sampleOffsets.get(s));
                    ch.write(ByteBuffer.wrap(payload(localSource, t.track, s)));
                }
            }
            ch.setPosition(maxEnd);
            long moovOffset = ch.position();
            MP4Util.writeMovie(ch, moov);
            return moovOffset;
        }
    }

    private static void pointLocalDrefAtOutput(Movie movie, File out) throws IOException {
        for (TrakBox trak : movie.getMoov().getTracks()) {
            DataRefBox dref = NodeBox.findFirstPath(trak, DataRefBox.class, Box.path("mdia.minf.dinf.dref"));
            dref.getBoxes().set(0, UrlBox.createUrlBox("file://" + out.getCanonicalPath()));
            trak.getSampleEntries()[0].setDrefInd((short) 1);
            trak.getSampleEntries()[1].setDrefInd((short) 2);
        }
    }

    private static void pointAllDrefAtOutput(Movie movie, File out) throws IOException {
        for (TrakBox trak : movie.getMoov().getTracks()) {
            DataRefBox dref = NodeBox.findFirstPath(trak, DataRefBox.class, Box.path("mdia.minf.dinf.dref"));
            for (int i = 0; i < dref.getBoxes().size(); i++)
                dref.getBoxes().set(i, UrlBox.createUrlBox("file://" + out.getCanonicalPath()));
            for (int i = 0; i < trak.getSampleEntries().length; i++)
                trak.getSampleEntries()[i].setDrefInd((short) (i + 1));
        }
    }

    private static void forceSingleEntry(TrakBox trak, int entry) {
        NodeBox stbl = trak.getStbl();
        SampleToChunkBox stsc = NodeBox.findFirst(stbl, SampleToChunkBox.class, "stsc");
        SampleToChunkEntry[] old = stsc.getSampleToChunk();
        SampleToChunkEntry[] replaced = new SampleToChunkEntry[old.length];
        for (int i = 0; i < old.length; i++)
            replaced[i] = new SampleToChunkEntry(old[i].getFirst(), old[i].getCount(), entry);
        stbl.replaceBox(SampleToChunkBox.createSampleToChunkBox(replaced));
    }

    private static void expectReject(Movie movie, File out, String message) throws IOException {
        boolean threw = false;
        try {
            new Flatten().flatten(movie, out);
        } catch (IOException | RuntimeException e) {
            threw = true;
        }
        check(threw, message);
        check(!out.exists() || out.length() == 0, "rejection leaves output untouched: " + message);
    }

    private static void checkPrefixPreserved(byte[] prefixBefore, File out, long oldMoovOffset, long sizeBefore)
            throws IOException {
        try (FileChannelWrapper ch = NIOUtils.readableChannel(out)) {
            Atom oldMoov = null;
            for (Atom atom : MP4Util.getRootAtoms(ch)) {
                if (atom.getOffset() == oldMoovOffset && "free".equals(atom.getHeader().getFourcc())) {
                    oldMoov = atom;
                    break;
                }
            }
            check(oldMoov != null, "old moov became a free atom at the same offset");
            check(oldMoovOffset + 4 >= 0, "sanity");
            byte[] now = readRange(out, 0, (int) sizeBefore);
            check(now.length == prefixBefore.length, "prefix length unchanged");
            for (int pos = 0; pos < prefixBefore.length; pos++) {
                boolean fourccByte = pos >= oldMoovOffset + 4 && pos < oldMoovOffset + 8;
                if (!fourccByte)
                    check(now[pos] == prefixBefore[pos], "prefix byte preserved at " + pos);
            }
            check(new String(Arrays.copyOfRange(now, (int) oldMoovOffset + 4, (int) oldMoovOffset + 8),
                    Platform.UTF_8).equals("free"), "only the moov fourcc changed");
        }
    }

    private static void checkSelfContained(File out) throws IOException {
        MovieBox moov = MP4Util.parseMovie(out);
        for (TrakBox trak : moov.getTracks()) {
            DataRefBox dref = NodeBox.findFirstPath(trak, DataRefBox.class, Box.path("mdia.minf.dinf.dref"));
            check(dref.getBoxes().size() == 1, "single data reference remains");
            Box only = dref.getBoxes().get(0);
            check(only instanceof AliasBox, "self reference is an alias box");
            check((((FullBox) only).getFlags() & 1) != 0, "self reference flag set");
            for (SampleEntry e : trak.getSampleEntries())
                check(e.getDrefInd() == 1, "sample entry normalized to self reference");
            check(trak.getStco() == null && trak.getCo64() != null, "co64 offset table present");
        }
    }

    private static void checkRawPayloads(Fixture fx, File out) throws IOException {
        MovieBox moov = MP4Util.parseMovie(out);
        try (FileChannelWrapper ch = NIOUtils.readableChannel(out)) {
            for (int t = 0; t < fx.tracks.size(); t++) {
                TrackSpec spec = fx.tracks.get(t);
                ChunkReader reader = new ChunkReader(moov.getTracks()[t], ch);
                int sampleCursor = 0;
                Chunk chunk;
                while ((chunk = reader.next()) != null) {
                    chunk.unpackSampleSizes();
                    ByteBuffer data = chunk.getData();
                    for (int s = 0; s < chunk.getSampleCount(); s++) {
                        byte[] got = new byte[chunk.getSampleSizes()[s]];
                        data.get(got);
                        check(Arrays.equals(got, payload(spec.sampleSource.get(sampleCursor), t, sampleCursor)),
                                "raw payload track=" + t + " sample=" + sampleCursor);
                        sampleCursor++;
                    }
                }
                check(sampleCursor == spec.sampleSizes.size(), "all raw samples seen track " + t);
            }
        }
    }

    private static void checkDemuxedTracks(Fixture fx, File out) throws IOException {
        try (FileChannelWrapper ch = NIOUtils.readableChannel(out)) {
            MP4Demuxer demux = MP4Demuxer.createRawMP4Demuxer(ch);
            List<? extends org.jcodec.common.DemuxerTrack> tracks = demux.getTracks();
            check(tracks.size() == fx.tracks.size(), "demuxer track count");
            for (int t = 0; t < tracks.size(); t++) {
                MP4DemuxerTrack dt = (MP4DemuxerTrack) tracks.get(t);
                TrackSpec spec = fx.tracks.get(t);
                int idx = 0;
                Packet p;
                while ((p = dt.nextFrame()) != null) {
                    byte[] got = NIOUtils.toArray(p.getData());
                    check(Arrays.equals(got, payload(spec.sampleSource.get(idx), t, idx)),
                            "demuxed payload track=" + t + " sample=" + idx);
                    idx++;
                }
                check(idx == spec.sampleSizes.size(), "demuxer sample count track " + t);
            }
        }
    }

    private static void checkAllFromSource(Fixture fx, File out, int source) throws IOException {
        try (FileChannelWrapper ch = NIOUtils.readableChannel(out)) {
            MP4Demuxer demux = MP4Demuxer.createRawMP4Demuxer(ch);
            List<? extends org.jcodec.common.DemuxerTrack> tracks = demux.getTracks();
            MP4DemuxerTrack dt = (MP4DemuxerTrack) tracks.get(0);
            int idx = 0;
            Packet p;
            while ((p = dt.nextFrame()) != null) {
                check(Arrays.equals(NIOUtils.toArray(p.getData()), payload(source, 0, idx)),
                        "legacy alias payload sample " + idx);
                idx++;
            }
            check(idx == fx.tracks.get(0).sampleSizes.size(), "legacy sample count");
        }
    }

    private static void checkTimeAndSync(Fixture fx, File out) throws IOException {
        MovieBox moov = MP4Util.parseMovie(out);
        for (int t = 0; t < fx.tracks.size(); t++) {
            TrackSpec spec = fx.tracks.get(t);
            TrakBox trak = moov.getTracks()[t];

            List<Integer> rebuiltDurs = new ArrayList<Integer>();
            for (TimeToSampleEntry e : trak.getStts().getEntries())
                for (int i = 0; i < e.getSampleCount(); i++)
                    rebuiltDurs.add(e.getSampleDuration());
            check(rebuiltDurs.equals(spec.sampleDurs), "sample durations preserved track " + t);

            List<Integer> rebuiltEntries = new ArrayList<Integer>();
            for (SampleToChunkEntry e : trak.getStsc().getSampleToChunk())
                for (int i = 0; i < e.getCount(); i++)
                    rebuiltEntries.add(e.getEntry());
            check(rebuiltEntries.equals(spec.sampleEntry), "stsc description choices preserved track " + t);

            int[] stss = trak.getStss().getSyncSamples();
            List<Integer> wantSync = new ArrayList<Integer>();
            for (int i = 0; i < spec.sampleSizes.size(); i++)
                if (i % 3 == 0)
                    wantSync.add(i + 1);
            check(Arrays.equals(stss, toInts(wantSync)), "sync samples preserved track " + t);

            List<Edit> edits = trak.getEdits();
            check(edits != null && edits.size() == 1 && edits.get(0).getMediaTime() == 0,
                    "edit list preserved track " + t);

            check(trak.getCtts() != null, "composition offsets present track " + t);
            int total = 0;
            for (CompositionOffsetsBox.Entry e : trak.getCtts().getEntries())
                total += e.count;
            check(total == spec.sampleSizes.size(), "composition offset coverage track " + t);

            long fileSize = out.length();
            long[] offsets = trak.getCo64().getChunkOffsets();
            check(offsets.length == spec.chunks.size(), "chunk count preserved track " + t);
            for (long o : offsets)
                check(o >= 0 && o < fileSize, "chunk offset inside file track " + t);
        }
    }

    private static byte[] readRange(File f, int at, int len) throws IOException {
        try (FileChannelWrapper ch = NIOUtils.readableChannel(f)) {
            ch.setPosition(at);
            return NIOUtils.toArray(NIOUtils.fetchFromChannel(ch, len));
        }
    }

    private static File newDir(String tag) throws IOException {
        File dir = File.createTempFile("multi-flatten-" + tag + "-", "");
        check(dir.delete(), "temp file removed to reuse as dir");
        check(dir.mkdir(), "temp dir created");
        return dir;
    }

    /**
     * Builds a non-self alias box (flags 0) carrying a UNIX absolute path extra
     * field, encoded with plain Java and parsed back through the repo box
     * factory. Field widths follow the AliasBox parser exactly.
     */
    private static AliasBox aliasTo(File target) throws IOException {
        // AliasBox.getUnixPath() prepends a slash, so the extra field stores
        // the path without its leading separator.
        byte[] unix = target.getCanonicalPath().substring(1).getBytes(Platform.UTF_8);
        ByteBuffer body = ByteBuffer.allocate(512);
        body.putInt(0); // full box: version 0, flags 0
        body.put(new byte[] { 'b', 'o', 'o', 'k' }); // type
        body.putShort((short) 0); // record size
        body.putShort((short) 2); // version
        body.putShort((short) 0); // kind
        putPascal(body, 27, new byte[0]); // volume name (1 length byte + 27)
        body.putInt(0); // volume create date
        body.putShort((short) 0); // volume signature
        body.putShort((short) 0); // volume type
        body.putInt(0); // parent dir id
        putPascal(body, 63, new byte[0]); // file name (1 length byte + 63)
        body.putInt(0); // file number
        body.putInt(0); // created local date
        body.put(new byte[] { ' ', ' ', ' ', ' ' }); // file type
        body.put(new byte[] { ' ', ' ', ' ', ' ' }); // creator
        body.putShort((short) 0); // nlvl from
        body.putShort((short) 0); // nlvl to
        body.putInt(0); // volume attributes
        body.putShort((short) 0); // fs id
        body.put(new byte[10]); // reserved
        body.putShort((short) AliasBox.UNIXAbsolutePath);
        body.putShort((short) unix.length);
        body.put(unix);
        if ((unix.length & 1) == 1)
            body.put((byte) 0);
        body.putShort((short) -1);
        body.putShort((short) 0);
        ((java.nio.Buffer) body).flip();

        ByteBuffer full = ByteBuffer.allocate(body.remaining() + 8);
        Header.createHeader(AliasBox.fourcc(), 8 + body.remaining()).write(full);
        full.put(body);
        ((java.nio.Buffer) full).flip();

        Header header = Header.read(full);
        Box parsed = BoxUtil.parseBox(full, header, new BoxFactory(new DataBoxes()));
        return (AliasBox) parsed;
    }

    private static void putPascal(ByteBuffer out, int fieldWidth, byte[] name) {
        out.put((byte) Math.min(name.length, fieldWidth));
        out.put(name, 0, Math.min(name.length, fieldWidth));
        for (int i = name.length; i < fieldWidth; i++)
            out.put((byte) 0);
    }
}
