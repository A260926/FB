import java.io.StringWriter;
import org.owasp.encoder.Encode;
import org.owasp.encoder.EncodedWriter;
import org.owasp.encoder.Encoders;

public class Baseline {
    public static void main(String[] args) throws Exception {
        StringWriter writer = new StringWriter();
        String value = "Earth & sky";
        Encode.forHtmlContent(writer, value);
        if (!"Earth &amp; sky".equals(writer.toString())) {
            throw new AssertionError("HTML content");
        }
        StringWriter chunked = new StringWriter();
        try (java.io.Writer encoding = new EncodedWriter(chunked, Encoders.HTML_CONTENT)) {
            encoding.write("Earth ");
            encoding.write("& sky");
        }
        if (!writer.toString().equals(chunked.toString())) {
            throw new AssertionError("ordinary streaming content");
        }
        System.out.println("BASELINE_JAVA_ENCODER html=Earth-&amp;-sky streaming=matched");
    }
}
