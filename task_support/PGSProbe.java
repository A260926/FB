import bdsup2sub.supstream.bd.SupBD;
import bdsup2sub.supstream.bd.SupBDWriter;
import java.nio.file.Files;
import java.nio.file.Path;

public final class PGSProbe {
    public static void main(String[] args) throws Exception {
        SupBD source = new SupBD("src/test/resources/test.sup");
        if (source.getFrameCount() != 1) throw new AssertionError("fixture frame count");
        source.decode(0);
        byte[] encoded = SupBDWriter.createSupFrame(source.getSubPicture(0),
            source.getBitmap(), source.getPalette());
        if (encoded.length < 100 || encoded[0] != 'P' || encoded[1] != 'G')
            throw new AssertionError("writer output");
        Path temporary = Files.createTempFile("writer-baseline", ".sup");
        try {
            Files.write(temporary, encoded);
            SupBD copy = new SupBD(temporary.toString());
            if (copy.getFrameCount() != 1) throw new AssertionError("roundtrip frame count");
            copy.decode(0);
            if (copy.getBitmap().getWidth() != source.getBitmap().getWidth()
             || copy.getBitmap().getHeight() != source.getBitmap().getHeight())
                throw new AssertionError("roundtrip bitmap shape");
            long visible = java.util.Arrays.stream(copy.getBitmap().toARGB(copy.getPalette()))
                .filter(pixel -> pixel >>> 24 != 0).count();
            if (visible == 0) throw new AssertionError("roundtrip bitmap is invisible");
            System.out.printf("PGS_WRITE_BASELINE packets=%d image=%dx%d visible=%d%n",
                countPackets(encoded), copy.getBitmap().getWidth(), copy.getBitmap().getHeight(), visible);
            copy.close();
        } finally {
            source.close();
            Files.delete(temporary);
        }
    }

    private static int countPackets(byte[] data) {
        int offset=0, packets=0;
        while (offset < data.length) {
            if (offset + 13 > data.length || data[offset] != 'P' || data[offset+1] != 'G')
                throw new AssertionError("invalid PGS packet boundary");
            int size=((data[offset+11] & 255) << 8) | (data[offset+12] & 255);
            offset += 13+size;
            packets++;
        }
        if (offset != data.length) throw new AssertionError("final boundary");
        return packets;
    }
}
