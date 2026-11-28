package org.jcodec.samples.mp4;

import java.io.File;
import java.nio.ByteBuffer;

import org.jcodec.common.io.NIOUtils;
import org.jcodec.common.io.SeekableByteChannel;
import org.jcodec.containers.mp4.BoxFactory;
import org.jcodec.containers.mp4.MP4Util;
import org.jcodec.containers.mp4.MP4Util.Movie;
import org.jcodec.containers.mp4.boxes.Box;
import org.jcodec.containers.mp4.boxes.DataRefBox;
import org.jcodec.containers.mp4.boxes.NodeBox;
import org.jcodec.containers.mp4.boxes.SampleDescriptionBox;
import org.jcodec.containers.mp4.boxes.SampleEntry;
import org.jcodec.containers.mp4.boxes.SampleToChunkBox;
import org.jcodec.containers.mp4.boxes.SampleToChunkBox.SampleToChunkEntry;
import org.jcodec.containers.mp4.boxes.TrakBox;
import org.jcodec.containers.mp4.boxes.UrlBox;
import org.jcodec.movtool.Flatten;

/**
 * Two ways to save a reference movie whose tracks pull samples from more than
 * one local media file.
 *
 * A track may carry several dref entries (absolute file:// URLs); each sample
 * description selects one through its data_reference_index (1-based), and stsc
 * selects the sample description of every chunk. Sources and descriptions may
 * therefore alternate within a single track. On save Flatten normalizes all of
 * that to one self reference and rewrites stsz/co64 to match the real bytes.
 *
 * Save style 1 - {@link Flatten#flatten}: a brand new self contained file with
 * the moov moved up front; every chunk is copied through the ChunkReader /
 * ChunkWriter chain.
 *
 * Save style 2 - {@link Flatten#flattenOnTop}: edits an existing file in place.
 * Chunks that already live in that file keep their original address and body,
 * chunks from external files are appended to a new mdat, and the old moov is
 * turned into a free box before the new moov is written at the end.
 */
public class MultiSourceFlattenDemo {

    public static void main(String[] args) throws Exception {
        if (args.length < 3) {
            System.out.println("Syntax: multiFlatten <ref movie> <second source mp4> <output mp4>");
            System.exit(-1);
        }
        File refMovieFile = new File(args[0]);
        File secondSource = new File(args[1]);
        File output = new File(args[2]);

        Movie movie = MP4Util.createRefFullMovieFromFile(refMovieFile);
        addSecondSource(movie.getMoov().getTracks()[0], secondSource);

        // Style 1: fresh self contained file, moov up front, all chunks copied.
        new Flatten().flatten(movie, output);

        // The same movie can instead be folded into a file that already holds
        // the first source's bytes: local chunks stay put, external ones are
        // appended.
        File onTop = new File(args[2] + ".ontop.mp4");
        NIOUtils.copyFile(refMovieFile, onTop);
        Movie onTopMovie = MP4Util.createRefFullMovieFromFile(refMovieFile);
        addSecondSource(onTopMovie.getMoov().getTracks()[0], secondSource);
        new Flatten().flattenOnTop(onTopMovie, onTop);

        // A processor, when set for a track, is invoked once per original sample
        // in sample order regardless of which source the bytes come from; the
        // recorded sample sizes follow whatever length it returns.
        Flatten withProcessor = new Flatten();
        withProcessor.setSampleProcessor(onTopMovie.getMoov().getTracks()[0], new Flatten.SampleProcessor() {
            @Override
            public ByteBuffer processSample(ByteBuffer src, double pts, double duration) {
                byte[] bytes = NIOUtils.toArray(src);
                ByteBuffer processed = ByteBuffer.allocate(bytes.length + 1);
                processed.put((byte) '#').put(bytes);
                processed.flip();
                return processed;
            }
        });
        File processed = new File(args[2] + ".processed.mp4");
        SeekableByteChannel out = null;
        try {
            out = NIOUtils.writableChannel(processed);
            // Caller-owned channels are kept open by Flatten; it only closes the
            // source channels it opened itself.
            withProcessor.flattenChannel(onTopMovie, out);
        } finally {
            if (out != null)
                out.close();
        }
    }

    /**
     * Adds a second absolute file:// data reference and a sample description
     * pointing at it, then makes the second chunk of the track switch over to
     * that description. Indices are 1-based, matching the MP4 boxes.
     */
    private static void addSecondSource(TrakBox track, File extraSource) throws Exception {
        DataRefBox dref = NodeBox.findFirstPath(track, DataRefBox.class, Box.path("mdia.minf.dinf.dref"));
        dref.add(UrlBox.createUrlBox("file://" + extraSource.getCanonicalPath()));

        SampleDescriptionBox stsd = track.getStsd();
        SampleDescriptionBox copy = (SampleDescriptionBox) NodeBox.cloneBox(stsd, 4096, BoxFactory.getDefault());
        SampleEntry second = (SampleEntry) copy.getBoxes().get(0);
        second.setDrefInd((short) 2);
        stsd.add(second);

        NodeBox stbl = NodeBox.findFirstPath(track, NodeBox.class, Box.path("mdia.minf.stbl"));
        SampleToChunkEntry[] old = track.getStsc().getSampleToChunk();
        SampleToChunkEntry[] grown = new SampleToChunkEntry[old.length + 1];
        grown[0] = new SampleToChunkEntry(1, old[0].getCount(), 1);
        grown[1] = new SampleToChunkEntry(2, 1, 2);
        for (int i = 1; i < old.length; i++)
            grown[i + 1] = new SampleToChunkEntry(old[i].getFirst() + 1, old[i].getCount(), old[i].getEntry());
        stbl.replaceBox(SampleToChunkBox.createSampleToChunkBox(grown));
    }
}
