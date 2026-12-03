import java.io.StringWriter;

import org.owasp.encoder.Encoders;
import org.owasp.encoder.FragmentChannel;
import org.owasp.encoder.FragmentSlot;

/**
 * Local runnable example for {@link FragmentChannel}: a notification page
 * whose ordered text fragments arrive from different threads.  The page body
 * uses the {@code html-content} context while an attribute value uses
 * {@code html-attribute}; each context gets its own channel so the two output
 * channels can never be mixed.
 *
 * <p>Compile and run with the core classes on the classpath, for example:</p>
 * <pre>
 *   javac --release 8 -d /tmp/enc-build $(find core/src/main/java -name '*.java') \
 *       task_support/ChannelExample.java
 *   java -cp /tmp/enc-build ChannelExample
 * </pre>
 */
public class ChannelExample {

    public static void main(String[] args) throws Exception {
        // One channel per output context; the context is fixed at construction.
        StringWriter bodySink = new StringWriter();
        StringWriter attrSink = new StringWriter();
        FragmentChannel body = new FragmentChannel(
                bodySink, Encoders.HTML_CONTENT, 16, 4096);
        FragmentChannel attr = new FragmentChannel(
                attrSink, Encoders.HTML_ATTRIBUTE, 16, 4096);

        // The renderer planned three numbered positions for each region.
        // Workers may submit them out of order; each slot may be chunked.
        String[] bodyFragments = {
                "通知：周五评审 <进度> 与 A&B",
                "请携带资料，引号 \" 即可",
                "结束表情 😀🎉（代理对可拆开提交）"
        };
        String[] attrFragments = {
                "notice-title",
                "Q1 <review> & plan",
                "中文属性值 😀"
        };

        // Submit slot 3 first, then 1, then 2 -- reverse arrival order.
        submitReverse(body, bodyFragments);
        submitReverse(attr, attrFragments);

        FragmentChannel.CloseResult bodyClose = body.close();
        FragmentChannel.CloseResult attrClose = attr.close();
        if (bodyClose != FragmentChannel.CloseResult.FINISHED
                || attrClose != FragmentChannel.CloseResult.FINISHED) {
            throw new IllegalStateException("channel close failed: "
                    + bodyClose + " / " + attrClose + " failure=" + body.failure());
        }
        // The application owns the underlying Writers and closes them itself.
        bodySink.close();
        attrSink.close();

        String page = "<section class=\"notice\">\n"
                + "  <h1 title=\"" + attrSink.toString() + "\">"
                + bodySink.toString() + "</h1>\n"
                + "</section>\n";
        System.out.println("---- encoded body channel (html-content) ----");
        System.out.println(bodySink);
        System.out.println("---- encoded attribute channel (html-attribute) ----");
        System.out.println(attrSink);
        System.out.println("---- assembled trusted shell + encoded fragments ----");
        System.out.println(page);
        System.out.println("CHANNEL_EXAMPLE_OK");
    }

    /**
     * Obtains slots 1..n and submits them in reverse number order, splitting
     * every fragment into two append calls to show multi-submit support.
     */
    private static void submitReverse(FragmentChannel channel, String[] fragments) {
        FragmentSlot[] slots = new FragmentSlot[fragments.length + 1];
        for (int i = 1; i <= fragments.length; i++) {
            slots[i] = channel.slot(i);
        }
        for (int id = fragments.length; id >= 1; id--) {
            String text = fragments[id - 1];
            int cut = text.length() / 2;
            FragmentChannel.SubmitResult r1 = slots[id].append(text.substring(0, cut));
            FragmentChannel.SubmitResult r2 = slots[id].append(text.substring(cut));
            FragmentChannel.SubmitResult done = slots[id].complete();
            if (!r1.isAccepted() || !r2.isAccepted() || !done.isAccepted()) {
                throw new IllegalStateException("submit failed for slot " + id
                        + ": " + r1 + ", " + r2 + ", " + done);
            }
        }
    }
}
