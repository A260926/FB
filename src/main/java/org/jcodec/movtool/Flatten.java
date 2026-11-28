package org.jcodec.movtool;

import static org.jcodec.common.io.NIOUtils.readableChannel;
import static org.jcodec.common.io.NIOUtils.writableChannel;

import java.io.File;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.LinkedList;
import java.util.List;
import java.util.Map;

import org.jcodec.common.io.FileChannelWrapper;
import org.jcodec.common.io.NIOUtils;
import org.jcodec.common.io.SeekableByteChannel;
import org.jcodec.containers.mp4.Chunk;
import org.jcodec.containers.mp4.ChunkReader;
import org.jcodec.containers.mp4.ChunkReader.SourceResolver;
import org.jcodec.containers.mp4.ChunkWriter;
import org.jcodec.containers.mp4.MP4Util;
import org.jcodec.containers.mp4.MP4Util.Atom;
import org.jcodec.containers.mp4.MP4Util.Movie;
import org.jcodec.containers.mp4.boxes.AliasBox;
import org.jcodec.containers.mp4.boxes.Box;
import org.jcodec.containers.mp4.boxes.ChunkOffsets64Box;
import org.jcodec.containers.mp4.boxes.ChunkOffsetsBox;
import org.jcodec.containers.mp4.boxes.DataRefBox;
import org.jcodec.containers.mp4.boxes.FullBox;
import org.jcodec.containers.mp4.boxes.Header;
import org.jcodec.containers.mp4.boxes.MovieBox;
import org.jcodec.containers.mp4.boxes.MovieExtendsBox;
import org.jcodec.containers.mp4.boxes.NodeBox;
import org.jcodec.containers.mp4.boxes.SampleDescriptionBox;
import org.jcodec.containers.mp4.boxes.SampleEntry;
import org.jcodec.containers.mp4.boxes.SampleSizesBox;
import org.jcodec.containers.mp4.boxes.SampleToChunkBox;
import org.jcodec.containers.mp4.boxes.SampleToChunkBox.SampleToChunkEntry;
import org.jcodec.containers.mp4.boxes.TimeToSampleBox;
import org.jcodec.containers.mp4.boxes.TimeToSampleBox.TimeToSampleEntry;
import org.jcodec.containers.mp4.boxes.TrakBox;
import org.jcodec.containers.mp4.boxes.UrlBox;
import org.jcodec.platform.Platform;

/**
 * This class is part of JCodec ( www.jcodec.org ) This software is distributed
 * under FreeBSD License
 *
 * Self contained movie creator.
 *
 * A single track may pull its chunks from several local media files: the
 * sample description chosen by stsc (1-based) carries a data_reference_index
 * (1-based) into the track's dref table. Every chunk is read through the
 * {@link ChunkReader}/{@link ChunkWriter} production chain from the file its
 * sample entry points at, so sources and sample descriptions may alternate
 * within one track. On save every sample entry is normalized to a single self
 * reference and the resulting MP4 is fully self contained.
 *
 * @author The JCodec project
 *
 */
public class Flatten {
    public static interface SampleProcessor {
        ByteBuffer processSample(ByteBuffer src, double pts, double duration) throws IOException;
    }

    public static void main1(String[] args) throws Exception {
        if (args.length < 2) {
            System.out.println("Syntax: self <ref movie> <out movie>");
            System.exit(-1);
        }
        File outFile = new File(args[1]);
        Platform.deleteFile(outFile);
        SeekableByteChannel input = null;
        try {
            input = readableChannel(new File(args[0]));
            Movie movie = MP4Util.parseFullMovieChannel(input);
            new Flatten().flatten(movie, outFile);
        } finally {
            if (input != null)
                input.close();
        }
    }

    /**
     * One resolved dref slot. Indices are 1-based in the boxes, so
     * {@link TrackPlan#refs}[i] describes dref entry i + 1.
     */
    static final class SourceRef {
        final boolean self;
        final File file;
        final String canonicalPath;
        SeekableByteChannel channel;

        SourceRef(boolean self, File file, String canonicalPath) {
            this.self = self;
            this.file = file;
            this.canonicalPath = canonicalPath;
        }

        boolean isLocal(String outCanonicalPath) {
            return self || (canonicalPath != null && canonicalPath.equals(outCanonicalPath));
        }
    }

    static final class TrackPlan {
        final TrakBox trak;
        final DataRefBox dref;
        final SampleEntry[] sampleEntries;
        final SourceRef[] refs;
        final long[] chunkOffsets;
        final int[] chunkSampleCounts;
        final int[] chunkEntries;
        final long[] chunkSizes;
        final int totalSamples;
        final boolean hasProcessor;

        TrackPlan(TrakBox trak, DataRefBox dref, SampleEntry[] sampleEntries, SourceRef[] refs, long[] chunkOffsets,
                int[] chunkSampleCounts, int[] chunkEntries, long[] chunkSizes, int totalSamples,
                boolean hasProcessor) {
            this.trak = trak;
            this.dref = dref;
            this.sampleEntries = sampleEntries;
            this.refs = refs;
            this.chunkOffsets = chunkOffsets;
            this.chunkSampleCounts = chunkSampleCounts;
            this.chunkEntries = chunkEntries;
            this.chunkSizes = chunkSizes;
            this.totalSamples = totalSamples;
            this.hasProcessor = hasProcessor;
        }

        SourceRef refForEntry(int entryNo) {
            int drefInd = sampleEntries[entryNo - 1].getDrefInd();
            return refs[drefInd - 1];
        }

        SeekableByteChannel channelForEntry(int entryNo) {
            return refForEntry(entryNo).channel;
        }

        SourceRef refForChunk(int chunk) {
            return refForEntry(chunkEntries[chunk]);
        }
    }

    /** Closes every channel opened by Flatten itself; caller channels are not registered. */
    private static final class SourceCloser {
        private final List<SeekableByteChannel> channels = new ArrayList<SeekableByteChannel>();

        void register(SeekableByteChannel channel) {
            channels.add(channel);
        }

        void closeAll() {
            for (int i = 0; i < channels.size(); i++) {
                NIOUtils.closeQuietly(channels.get(i));
            }
        }
    }

    public List<ProgressListener> listeners;
    private Map<TrakBox, SampleProcessor> sampleProcessors = new HashMap<TrakBox, SampleProcessor>();

    public Flatten() {
        this.listeners = new ArrayList<Flatten.ProgressListener>();
    }

    public interface ProgressListener {
        public void trigger(int progress);
    }

    public void addProgressListener(ProgressListener listener) {
        this.listeners.add(listener);
    }

    public boolean setSampleProcessor(TrakBox trak, SampleProcessor processor) {
        this.sampleProcessors.put(trak, processor);
        return true;
    }

    public void flattenChannel(Movie movie, SeekableByteChannel out) throws IOException {
        MovieBox moov = movie.getMoov();

        if (!moov.isPureRefMovie())
            throw new IllegalArgumentException("movie should be reference");

        // Everything is validated and every source is opened before the output
        // channel is touched: a rejection leaves movie and output untouched.
        List<TrackPlan> plans = buildPlans(moov, null);
        SourceCloser closer = new SourceCloser();
        try {
            openSourceChannels(plans, null, closer);
            verifySourceRanges(plans, null);

            out.setPosition(0);
            MP4Util.writeFullMovie(out, movie);

            int extraSpace = calcSpaceReq(moov);
            ByteBuffer buf = ByteBuffer.allocate(extraSpace);
            out.write(buf);

            long mdatOff = out.position();
            flattenInt(out, moov, plans, false, null);
            long mdatSize = out.position() - mdatOff;
            out.setPosition(0);
            MP4Util.writeFullMovie(out, movie);

            long extra = mdatOff - out.position();
            if (extra < 0)
                throw new IOException("Not enough space to write the header");
            if (extra > 0)
                writeHeader(Header.createHeader("free", extra), out);

            out.setPosition(mdatOff);
            writeHeader(Header.createHeader("mdat", mdatSize), out);
        } finally {
            closer.closeAll();
        }
    }

    public void flattenOnTop(Movie movie, File outF) throws IOException {
        MovieBox moov = movie.getMoov();
        if (!moov.isPureRefMovie())
            throw new IllegalArgumentException("movie should be reference");

        String outCanonicalPath = outF.getCanonicalPath();
        List<TrackPlan> plans = buildPlans(moov, outCanonicalPath);
        SourceCloser closer = new SourceCloser();
        FileChannelWrapper out = null;
        try {
            openSourceChannels(plans, outCanonicalPath, closer);

            out = NIOUtils.rwChannel(outF);
            // All ranges, including chunks kept in the output file, are proven
            // readable before the first byte of the movie is modified.
            verifySourceRanges(plans, out);

            out.setPosition(0);
            Atom atom = MP4Util.getMoov(MP4Util.getRootAtoms(out));
            if (atom == null)
                throw new IOException("No moov atom in " + outF);
            long pos = atom.getOffset() + atom.getHeader().headerSize() - 4;
            out.setPosition(pos);
            out.write(ByteBuffer.wrap(new byte[] { 'f', 'r', 'e', 'e' }));

            // Go to the end
            out.setPosition(out.size());
            long mdatOff = out.position();
            flattenInt(out, moov, plans, true, outCanonicalPath);
            long mdatSize = out.position() - mdatOff;

            boolean appendedData = mdatSize > 16;
            if (!appendedData) {
                // Every chunk stayed in place and was not processed: drop the
                // empty mdat placeholder so no local payload is appended.
                out.truncate(mdatOff);
                out.setPosition(mdatOff);
            }

            // The new moov is always written at the end of the file, after any
            // appended mdat. Reads of old chunks go through separate channels,
            // so this append position is only moved by the writes above.
            MP4Util.writeMovie(out, movie.getMoov());

            if (appendedData) {
                out.setPosition(mdatOff);
                writeHeader(Header.createHeader("mdat", mdatSize), out);
            }
        } finally {
            closer.closeAll();
            NIOUtils.closeQuietly(out);
        }
    }

    private void flattenInt(SeekableByteChannel out, MovieBox moov, List<TrackPlan> plans, boolean onTop,
            String outCanonicalPath) throws IOException {
        writeHeader(Header.createHeader("mdat", 0x100000001L), out);

        int trackCount = plans.size();
        ChunkReader[] readers = new ChunkReader[trackCount];
        ChunkWriter[] writers = new ChunkWriter[trackCount];
        Chunk[] head = new Chunk[trackCount];
        int totalChunks = 0, writtenChunks = 0, lastProgress = 0;
        long[] off = new long[trackCount];
        for (int i = 0; i < trackCount; i++) {
            final TrackPlan plan = plans.get(i);
            readers[i] = new ChunkReader(plan.trak, new SourceResolver() {
                @Override
                public SeekableByteChannel channelForEntry(int entryNo) {
                    return plan.channelForEntry(entryNo);
                }
            });
            totalChunks += readers[i].size();

            writers[i] = new ChunkWriter(plan.trak, null, out);
            head[i] = readers[i].next();
            if (plan.trak.isVideo())
                off[i] = 2L * moov.getTimescale();
        }

        while (true) {
            int min = -1;
            for (int i = 0; i < readers.length; i++) {
                if (head[i] == null)
                    continue;

                if (min == -1)
                    min = i;
                else {
                    long iTv = moov.rescale(head[i].getStartTv(), plans.get(i).trak.getTimescale()) + off[i];
                    long minTv = moov.rescale(head[min].getStartTv(), plans.get(min).trak.getTimescale()) + off[min];
                    if (iTv < minTv)
                        min = i;
                }
            }
            if (min == -1)
                break;

            TrackPlan plan = plans.get(min);
            SampleProcessor processor = sampleProcessors.get(plan.trak);
            if (processor != null) {
                // Processed tracks always re-read the original bytes (local and
                // external alike) and append the processed payload once.
                Chunk orig = head[min];
                orig.unpackSampleSizes();
                writers[min].write(processChunk(processor, orig, plan.trak));
            } else if (onTop && plan.refForEntry(head[min].getEntry()).isLocal(outCanonicalPath)) {
                // Local unprocessed chunk: keep its original address and body.
                writers[min].skip(head[min]);
            } else {
                writers[min].write(head[min]);
            }
            writtenChunks++;
            head[min] = readers[min].next();

            lastProgress = calcProgress(totalChunks, writtenChunks, lastProgress);
        }

        // All reads are done by now, it is safe to rewrite the tables and clean
        // the drefs down to a single self reference.
        for (int i = 0; i < trackCount; i++) {
            writers[i].apply();
        }
    }

    private static Chunk processChunk(SampleProcessor processor, Chunk orig, TrakBox track) throws IOException {
        ByteBuffer src = NIOUtils.duplicate(orig.getData());
        int[] sampleSizes = orig.getSampleSizes();
        int[] sampleDurs = orig.getSampleDurs();
        boolean uneqDur = orig.getSampleDur() == Chunk.UNEQUAL_DUR;
        List<ByteBuffer> modSamples = new LinkedList<ByteBuffer>();
        int totalSize = 0;
        int totalDur = 0;
        for (int ss = 0; ss < sampleSizes.length; ss++) {
            ByteBuffer sample = NIOUtils.read(src, sampleSizes[ss]);
            int sampleDur = uneqDur ? sampleDurs[ss] : orig.getSampleDur();

            ByteBuffer modSample = processor.processSample(sample,
                    ((double) (totalDur + orig.getStartTv())) / track.getTimescale(),
                    ((double) sampleDur) / track.getTimescale());
            totalDur += sampleDur;
            modSamples.add(modSample);
            totalSize += modSample.remaining();
        }
        byte[] result = new byte[totalSize];
        int[] modSizes = new int[modSamples.size()];
        int ss = 0;
        ByteBuffer tmp = ByteBuffer.wrap(result);
        for (ByteBuffer byteBuffer : modSamples) {
            modSizes[ss++] = byteBuffer.remaining();
            tmp.put(byteBuffer);
        }

        Chunk mod = Chunk.createFrom(orig);
        mod.setSampleSizes(modSizes);
        mod.setData(ByteBuffer.wrap(result));
        return mod;
    }

    private void writeHeader(Header header, SeekableByteChannel out) throws IOException {
        ByteBuffer bb = ByteBuffer.allocate(16);
        header.write(bb);
        ((java.nio.Buffer)bb).flip();
        out.write(bb);
    }

    private int calcProgress(int totalChunks, int writtenChunks, int lastProgress) {
        int curProgress = 100 * writtenChunks / totalChunks;
        if (lastProgress < curProgress) {
            lastProgress = curProgress;
            for (ProgressListener pl : this.listeners)
                pl.trigger(lastProgress);
        }
        return lastProgress;
    }

    private int calcSpaceReq(MovieBox movie) {
        int sum = 0;
        TrakBox[] tracks = movie.getTracks();
        for (TrakBox trakBox : tracks) {
            ChunkOffsetsBox stco = trakBox.getStco();
            if (stco != null)
                sum += stco.getChunkOffsets().length * 4;
            // A processor may split a default-size stsz into an explicit size
            // table; reserve room for the per-sample entries.
            SampleSizesBox stsz = trakBox.getStsz();
            if (stsz != null && stsz.getDefaultSize() != 0)
                sum += stsz.getCount() * 4;
        }
        return sum;
    }

    /**
     * Validates every track and resolves its data references without touching
     * either the movie boxes or any output channel. Any malformed input throws
     * before the first modification happens.
     *
     * @param outCanonicalPath canonical path of the output file for on-top
     *                         saves, {@code null} for channel saves
     */
    private List<TrackPlan> buildPlans(MovieBox movie, String outCanonicalPath) throws IOException {
        if (movie == null)
            throw new IOException("Null movie");
        TrakBox[] tracks = movie.getTracks();
        if (tracks == null || tracks.length == 0)
            throw new IOException("Movie has no tracks");
        if (NodeBox.findFirst(movie, MovieExtendsBox.class, "mvex") != null)
            throw new IOException("Fragmented movies are not supported");

        List<TrackPlan> plans = new ArrayList<TrackPlan>(tracks.length);
        for (int t = 0; t < tracks.length; t++) {
            plans.add(buildTrackPlan(tracks[t], outCanonicalPath));
        }
        return plans;
    }

    private TrackPlan buildTrackPlan(TrakBox trak, String outCanonicalPath) throws IOException {
        DataRefBox dref = NodeBox.findFirstPath(trak, DataRefBox.class, Box.path("mdia.minf.dinf.dref"));
        if (dref == null)
            throw new IOException("No data references");
        List<Box> drefBoxes = dref.getBoxes();
        if (drefBoxes.isEmpty())
            throw new IOException("Empty data reference table");

        SampleDescriptionBox stsd = trak.getStsd();
        if (stsd == null || stsd.getBoxes().isEmpty())
            throw new IOException("No sample descriptions");
        SampleEntry[] sampleEntries = trak.getSampleEntries();
        if (sampleEntries == null || sampleEntries.length == 0)
            throw new IOException("No sample entries");

        SourceRef[] refs = new SourceRef[drefBoxes.size()];
        for (int i = 0; i < drefBoxes.size(); i++) {
            refs[i] = resolveSourceRef(drefBoxes.get(i));
        }
        for (int i = 0; i < sampleEntries.length; i++) {
            int drefInd = sampleEntries[i].getDrefInd();
            if (drefInd < 1 || drefInd > refs.length)
                throw new IOException("Sample entry " + (i + 1) + " has invalid data reference index " + drefInd);
        }

        SampleToChunkBox stsc = trak.getStsc();
        if (stsc == null)
            throw new IOException("No sample-to-chunk table");
        SampleToChunkEntry[] s2c = stsc.getSampleToChunk();
        if (s2c == null || s2c.length == 0)
            throw new IOException("Empty sample-to-chunk table");
        if (s2c[0].getFirst() != 1)
            throw new IOException("First sample-to-chunk entry must start at chunk 1");
        for (int i = 0; i < s2c.length; i++) {
            SampleToChunkEntry row = s2c[i];
            if (i > 0 && row.getFirst() <= s2c[i - 1].getFirst())
                throw new IOException("Sample-to-chunk entries must be ordered by first chunk");
            if (row.getFirst() < 1 || row.getFirst() > chunkCount)
                throw new IOException("Sample-to-chunk first chunk out of range: " + row.getFirst());
            if (row.getCount() < 1)
                throw new IOException("Sample-to-chunk entry with no samples");
            if (row.getEntry() < 1 || row.getEntry() > sampleEntries.length)
                throw new IOException("Sample description index out of range: " + row.getEntry());
        }

        ChunkOffsetsBox stco = trak.getStco();
        ChunkOffsets64Box co64 = trak.getCo64();
        if (stco == null && co64 == null)
            throw new IOException("No chunk offset table");
        if (stco != null && co64 != null)
            throw new IOException("Both stco and co64 are present");
        long[] chunkOffsets = stco != null ? stco.getChunkOffsets() : co64.getChunkOffsets();
        if (chunkOffsets == null || chunkOffsets.length == 0)
            throw new IOException("Track has no chunks");
        int chunkCount = chunkOffsets.length;

        SampleSizesBox stsz = trak.getStsz();
        if (stsz == null)
            throw new IOException("No sample sizes table");
        TimeToSampleBox stts = trak.getStts();
        if (stts == null || stts.getEntries() == null || stts.getEntries().length == 0)
            throw new IOException("No time-to-sample table");

        // Expand stsc into per-chunk sample counts exactly like ChunkReader.
        int[] chunkSampleCounts = new int[chunkCount];
        int[] chunkEntries = new int[chunkCount];
        int s2cIndex = 0;
        int stscSamples = 0;
        for (int chunk = 0; chunk < chunkCount; chunk++) {
            if (s2cIndex + 1 < s2c.length && chunk + 1 == s2c[s2cIndex + 1].getFirst())
                s2cIndex++;
            SampleToChunkEntry entry = s2c[s2cIndex];
            chunkSampleCounts[chunk] = entry.getCount();
            chunkEntries[chunk] = entry.getEntry();
            stscSamples += entry.getCount();
        }

        int stszCount = stsz.getDefaultSize() > 0 ? stsz.getCount()
                : (stsz.getSizes() == null ? 0 : stsz.getSizes().length);
        if (stszCount != stscSamples)
            throw new IOException("Sample count mismatch: stsz=" + stszCount + " stsc=" + stscSamples);

        int sttsSamples = 0;
        TimeToSampleEntry[] tts = stts.getEntries();
        for (int i = 0; i < tts.length; i++) {
            if (tts[i].getSampleCount() < 1)
                throw new IOException("Time-to-sample entry with no samples");
            sttsSamples += tts[i].getSampleCount();
        }
        if (sttsSamples != stscSamples)
            throw new IOException("Sample count mismatch: stts=" + sttsSamples + " stsc=" + stscSamples);

        // Compute each chunk's byte span from stsz so source ranges can be
        // checked before any write.
        long[] chunkSizes = new long[chunkCount];
        int sampleNo = 0;
        for (int chunk = 0; chunk < chunkCount; chunk++) {
            int count = chunkSampleCounts[chunk];
            long size;
            if (stsz.getDefaultSize() > 0) {
                size = (long) stsz.getDefaultSize() * count;
            } else {
                size = 0;
                int[] sizes = stsz.getSizes();
                for (int s = 0; s < count; s++) {
                    size += sizes[sampleNo + s];
                }
            }
            chunkSizes[chunk] = size;
            sampleNo += count;
            if (chunkOffsets[chunk] < 0)
                throw new IOException("Negative chunk offset");
        }

        return new TrackPlan(trak, dref, sampleEntries, refs, chunkOffsets, chunkSampleCounts, chunkEntries,
                chunkSizes, stscSamples, sampleProcessors.containsKey(trak));
    }

    private SourceRef resolveSourceRef(Box box) throws IOException {
        if (box instanceof FullBox && (((FullBox) box).getFlags() & 0x1) != 0) {
            // Self reference (flag 1), historically an AliasBox.
            return new SourceRef(true, null, null);
        }
        File file = resolveDataRef(box);
        String canonical = file.getCanonicalPath();
        return new SourceRef(false, file, canonical);
    }

    /**
     * Opens read channels for every data reference actually reached from a
     * sample entry. The same physical file is opened once even when shared by
     * several tracks. All opened channels are registered with {@code closer}
     * and are never the caller-owned output channel.
     */
    private void openSourceChannels(List<TrackPlan> plans, String outCanonicalPath, SourceCloser closer)
            throws IOException {
        Map<String, SeekableByteChannel> byCanonical = new HashMap<String, SeekableByteChannel>();
        for (TrackPlan plan : plans) {
            boolean[] used = new boolean[plan.refs.length];
            for (int i = 0; i < plan.sampleEntries.length; i++) {
                used[plan.sampleEntries[i].getDrefInd() - 1] = true;
            }
            for (int i = 0; i < plan.refs.length; i++) {
                if (!used[i])
                    continue;
                SourceRef ref = plan.refs[i];
                if (ref.self) {
                    if (outCanonicalPath == null)
                        throw new IOException("Self reference is only valid for on-top saves");
                    if (!plan.hasProcessor)
                        continue;
                } else if (outCanonicalPath != null && ref.isLocal(outCanonicalPath) && !plan.hasProcessor) {
                    // Local unprocessed chunks are kept in place, no read needed.
                    continue;
                }

                String key = ref.self ? outCanonicalPath : ref.canonicalPath;
                SeekableByteChannel channel = byCanonical.get(key);
                if (channel == null) {
                    File file = ref.self ? new File(outCanonicalPath) : ref.file;
                    if (!file.isFile())
                        throw new IOException("Source does not exist: " + file);
                    channel = NIOUtils.readableChannel(file);
                    byCanonical.put(key, channel);
                    closer.register(channel);
                }
                ref.channel = channel;
            }
        }
    }

    /**
     * Proves every chunk fits inside the file it will be read from. Chunks kept
     * in place (no opened channel) are checked against the output file, which is
     * opened read-write but only positioned and sized here.
     */
    private void verifySourceRanges(List<TrackPlan> plans, SeekableByteChannel outChannel) throws IOException {
        Map<SeekableByteChannel, Long> sizes = new HashMap<SeekableByteChannel, Long>();
        for (TrackPlan plan : plans) {
            for (int chunk = 0; chunk < plan.chunkOffsets.length; chunk++) {
                SourceRef ref = plan.refForChunk(chunk);
                SeekableByteChannel channel = ref.channel;
                if (channel == null) {
                    if (outChannel == null)
                        throw new IOException("No source channel for chunk " + (chunk + 1));
                    channel = outChannel;
                }
                Long size = sizes.get(channel);
                if (size == null) {
                    size = channel.size();
                    sizes.put(channel, size);
                }
                long end = plan.chunkOffsets[chunk] + plan.chunkSizes[chunk];
                if (end > size)
                    throw new IOException("Source range out of file: offset=" + plan.chunkOffsets[chunk] + " size="
                            + plan.chunkSizes[chunk] + " fileSize=" + size);
            }
        }
    }

    public File resolveDataRef(Box box) throws IOException {
        if (box instanceof UrlBox) {
            String url = ((UrlBox) box).getUrl();
            if (url == null || !url.startsWith("file://"))
                throw new RuntimeException("Only file:// urls are supported in data reference");
            return new File(url.substring(7));
        } else if (box instanceof AliasBox) {
            String uxPath = ((AliasBox) box).getUnixPath();
            if (uxPath == null)
                throw new RuntimeException("Could not resolve alias");
            return new File(uxPath);
        } else {
            throw new RuntimeException(box.getHeader().getFourcc() + " dataref type is not supported");
        }
    }

    public void flatten(Movie movie, File video) throws IOException {
        Platform.deleteFile(video);
        SeekableByteChannel out = null;
        try {
            out = writableChannel(video);
            flattenChannel(movie, out);
        } finally {
            if (out != null)
                out.close();
        }
    }
}
