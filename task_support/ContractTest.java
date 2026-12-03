import java.io.IOException;
import java.io.StringWriter;
import java.io.Writer;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.TimeUnit;

import org.owasp.encoder.Encoders;
import org.owasp.encoder.Encoder;
import org.owasp.encoder.Encode;
import org.owasp.encoder.EncodedWriter;
import org.owasp.encoder.FragmentChannel;
import org.owasp.encoder.FragmentSlot;
import org.owasp.encoder.UnsupportedContextException;

/**
 * Contract checks for the context-fixed, numbered fragment channel
 * ({@link FragmentChannel}).  Run via {@code bash task_support/check.sh};
 * a successful run prints exactly {@code CONTRACT_OK} as its last line.
 */
public class ContractTest {

    private static int checks = 0;

    private static void check(boolean condition, String message) {
        if (!condition) {
            throw new AssertionError("CHECK FAILED: " + message);
        }
        checks++;
    }

    public static void main(String[] args) throws Exception {
        System.out.println("ContractTest: FragmentChannel contract checks");

        testReverseOrderPlainAndUnicode();
        testContentAndAttributeChannelsSeparated();
        testQuotaSlotLimitThenContinue();
        testQuotaCharLimitAtomicAndRecover();
        testCloseLifecycleAndWriterOwnership();
        testUnknownContextIsDistinctResult();
        testWriterFailureTerminatesChannel();
        testWriterFailureAtClose();
        testSurrogatePairsSplitAcrossSubmissions();
        testConcurrentOutOfOrderSubmissions();

        System.out.println("ContractTest: " + checks + " assertions passed");
        System.out.println("CONTRACT_OK");
    }

    // ------------------------------------------------------------------
    // Required scenario: numbered slots submitted in reverse order, with
    // ordinary copy and Unicode text, come out in continuous number order.
    // ------------------------------------------------------------------
    private static void testReverseOrderPlainAndUnicode() {
        List<String> numbered = Arrays.asList("1", "2", "3", "4");
        String out = exercise(Encoders.HTML_CONTENT, numbered, reverseOrder(4), 8, 64, false);
        check("1234".equals(out), "reverse-order numeric output must be 1234 but was: " + out);

        List<String> marked = Arrays.asList("A&", "B<", "C>", "D\"");
        String encoded = exercise(Encoders.HTML_CONTENT, marked, reverseOrder(4), 8, 64, false);
        check("A&amp;B&lt;C&gt;D\"".equals(encoded),
                "reverse-order encoded output mismatch: " + encoded);

        List<String> copy = Arrays.asList(
                "通知：本周五 15:00 开会，",
                "议程：进度 A&B、<标题> 与 > 符号；",
                "引文用 \"双引号\" 和 '单引号'；",
                "Unicode：中文、😀、🎉、—、≤，完毕。");
        String full = join(copy);
        String got = exercise(Encoders.HTML_CONTENT, copy, reverseOrder(copy.size()),
                32, 1 << 16, true);
        check(got.equals(Encode.forHtmlContent(full)),
                "Unicode reverse-order channel must equal Encode.forHtmlContent");
        check(got.contains("通知") && got.contains("中文"), "Chinese text preserved");
        check(got.contains("😀") && got.contains("🎉"), "emoji preserved");
        check(got.contains("&amp;") && got.contains("&lt;") && got.contains("&gt;"),
                "content context escapes & < >");
        System.out.println("  ok: reverse numbering, plain copy and Unicode");
    }

    // ------------------------------------------------------------------
    // Required scenario: HTML body content and HTML attribute values use
    // independent context channels and produce context-specific output.
    // ------------------------------------------------------------------
    private static void testContentAndAttributeChannelsSeparated() throws Exception {
        List<String> fragments = Arrays.asList(
                "通知标题：季度回顾",
                "正文含 A&B、<b>标签</b> 与 > 大于号",
                "属性值含 \"双引号\" 与 '单引号' 和 Unicode 😀🎉",
                "结尾中文 —— 结束");
        String full = join(fragments);
        List<Integer> reverse = reverseOrder(fragments.size());

        String body = exercise(Encoders.HTML_CONTENT, fragments, reverse, 32, 1 << 16, true);
        String attr = exercise(Encoders.HTML_ATTRIBUTE, fragments, reverse, 32, 1 << 16, true);

        check(body.equals(Encode.forHtmlContent(full)), "body channel equals one-shot content encoding");
        check(attr.equals(Encode.forHtmlAttribute(full)), "attribute channel equals one-shot attribute encoding");

        // The existing streaming EncodedWriter path must agree with the channel.
        check(body.equals(streamWithEncodedWriter(Encoders.HTML_CONTENT, fragments)),
                "body channel matches EncodedWriter streaming");
        check(attr.equals(streamWithEncodedWriter(Encoders.HTML_ATTRIBUTE, fragments)),
                "attribute channel matches EncodedWriter streaming");

        // Context-specific character handling proves the channels never share
        // the wrong encoding channel.
        check(body.contains("&amp;") && body.contains("&lt;") && body.contains("&gt;"),
                "body encodes & < >");
        check(!body.contains("&#34;") && !body.contains("&#39;"),
                "body (html-content) leaves quotes literal: " + body);
        check(body.contains("\"") && body.contains("'"), "body keeps quote characters");

        check(attr.contains("&amp;") && attr.contains("&lt;"), "attribute encodes & <");
        check(attr.contains("&#34;") && attr.contains("&#39;"),
                "attribute encodes double and single quotes");
        check(!attr.contains("&gt;"), "attribute context does not encode >: " + attr);
        check(attr.contains(">"), "attribute keeps > literal");

        check(!body.equals(attr), "body and attribute outputs must differ");
        check(body.contains("😀") && attr.contains("😀"), "Unicode survives both channels");
        System.out.println("  ok: html-content and html-attribute channels stay separate");
    }

    // ------------------------------------------------------------------
    // Required scenario: quota rejection is a distinct result, changes no
    // quota state, and writing continues afterwards to a correct result.
    // Slot-count dimension.
    // ------------------------------------------------------------------
    private static void testQuotaSlotLimitThenContinue() {
        StringWriter sink = new StringWriter();
        FragmentChannel ch = new FragmentChannel(sink, Encoders.HTML_CONTENT, 2, 1000);
        FragmentSlot s1 = ch.slot(1);
        FragmentSlot s2 = ch.slot(2);
        FragmentSlot s3 = ch.slot(3);

        check(s1.append("a").isAccepted(), "slot1 accepted");
        check(s2.append("b").isAccepted(), "slot2 accepted");
        check(ch.pendingSlots() == 2 && ch.pendingChars() == 2, "backlog should be 2 slots / 2 chars");

        FragmentChannel.SubmitResult rejected = s3.append("X");
        check(rejected.status() == FragmentChannel.Status.QUOTA_EXCEEDED,
                "third slot must get QUOTA_EXCEEDED, got " + rejected);
        check(rejected.acceptedChars() == 0, "rejected submission accepts zero chars");
        check(ch.pendingSlots() == 2 && ch.pendingChars() == 2,
                "quota rejection must not change remaining capacity");

        // Emitting the contiguous prefix releases slot quota.
        check(s1.complete().isAccepted(), "slot1 complete");
        check(ch.pendingSlots() == 1 && ch.pendingChars() == 1,
                "emitted slot1 should release one slot and one char");

        // The previously rejected slot can now be submitted and the stream
        // still comes out in numbered order.
        check(s3.append("c").isAccepted(), "slot3 accepted after quota release");
        check(s2.complete().isAccepted(), "slot2 complete");
        check(s3.complete().isAccepted(), "slot3 complete");
        check(ch.close() == FragmentChannel.CloseResult.FINISHED, "close after quota recovery");
        check("abc".equals(sink.toString()), "output after slot-quota recovery: " + sink);
        System.out.println("  ok: slot-count quota rejection and continued writing");
    }

    // ------------------------------------------------------------------
    // Quota character-count dimension: atomic rejection at the chunk boundary,
    // no new slot state, and continued writes after the quota frees.
    // ------------------------------------------------------------------
    private static void testQuotaCharLimitAtomicAndRecover() {
        StringWriter sink = new StringWriter();
        FragmentChannel ch = new FragmentChannel(sink, Encoders.HTML_CONTENT, 8, 5);
        FragmentSlot s1 = ch.slot(1);

        check(s1.append("123").isAccepted(), "3 chars accepted");
        check(s1.append("45").isAccepted(), "two more chars reach the limit");
        check(ch.pendingChars() == 5, "pending chars at limit");

        FragmentChannel.SubmitResult overflow = s1.append("6");
        check(overflow.status() == FragmentChannel.Status.QUOTA_EXCEEDED,
                "sixth char must be rejected: " + overflow);
        check(ch.pendingChars() == 5, "character quota unchanged after rejection");

        FragmentSlot s2 = ch.slot(2);
        FragmentChannel.SubmitResult big = s2.append("abcdef");
        check(big.status() == FragmentChannel.Status.QUOTA_EXCEEDED,
                "oversized new slot rejected: " + big);
        check(ch.pendingChars() == 5 && ch.pendingSlots() == 1,
                "rejected new slot must not be registered");

        check(s1.complete().isAccepted(), "slot1 completes and emits 12345");
        check(ch.pendingChars() == 0 && ch.pendingSlots() == 0, "quota fully released after emit");

        check(s2.append("ok").isAccepted(), "writing continues after quota failure");
        check(s2.complete().isAccepted(), "slot2 complete");
        check(ch.close() == FragmentChannel.CloseResult.FINISHED, "close");
        check("12345ok".equals(sink.toString()),
                "character-quota recovery output mismatch: " + sink);
        System.out.println("  ok: character-count quota is atomic and recoverable");
    }

    // ------------------------------------------------------------------
    // Distinct duplicate-close result; submissions after close are rejected;
    // the channel never closes the caller's Writer but still flushes the tail.
    // ------------------------------------------------------------------
    private static void testCloseLifecycleAndWriterOwnership() {
        TrackingWriter out = new TrackingWriter();
        FragmentChannel ch = new FragmentChannel(out, Encoders.HTML_CONTENT, 4, 64);
        FragmentSlot s1 = ch.slot(1);
        check(s1.append("hi & bye").isAccepted(), "append before close");
        check(s1.complete().isAccepted(), "complete before close");

        FragmentChannel.CloseResult first = ch.close();
        check(first == FragmentChannel.CloseResult.FINISHED, "first close must be FINISHED: " + first);
        FragmentChannel.CloseResult duplicate = ch.close();
        check(duplicate == FragmentChannel.CloseResult.ALREADY_CLOSED,
                "duplicate close must have its own ALREADY_CLOSED result: " + duplicate);

        FragmentChannel.SubmitResult late = ch.slot(2).append("late");
        check(late.status() == FragmentChannel.Status.CHANNEL_CLOSED,
                "submit after close must be CHANNEL_CLOSED: " + late);

        check(out.closeCalls == 0, "channel must not close the underlying Writer");
        check("hi &amp; bye".equals(out.toString()),
                "encoder tail must be drained at close: " + out);

        out.close();
        check(out.closeCalls == 1, "caller closes the underlying Writer exactly once");
        System.out.println("  ok: duplicate close, closed-state rejection and Writer ownership");
    }

    // ------------------------------------------------------------------
    // "Wrong context" is an independent result: an unknown context name is
    // rejected by the existing context factory with the dedicated exception.
    // ------------------------------------------------------------------
    private static void testUnknownContextIsDistinctResult() {
        try {
            new FragmentChannel(new StringWriter(), "context-that-does-not-exist", 2, 64);
            throw new AssertionError("unknown context must throw UnsupportedContextException");
        } catch (UnsupportedContextException expected) {
            check(expected.getMessage() != null
                    && expected.getMessage().contains("context-that-does-not-exist"),
                    "exception must name the bad context: " + expected.getMessage());
        }

        try {
            new FragmentChannel(new StringWriter(), (String) null, 2, 64);
            throw new AssertionError("null context must throw NullPointerException");
        } catch (NullPointerException expected) {
            // expected: the context factory rejects null names
        }

        try {
            new FragmentChannel(new StringWriter(), Encoders.HTML_CONTENT, 0, 64);
            throw new AssertionError("zero slot limit must be rejected");
        } catch (IllegalArgumentException expected) {
            // expected: limits are validated at construction
        }
        System.out.println("  ok: wrong/unknown context and invalid limits are distinct results");
    }

    // ------------------------------------------------------------------
    // Required scenario: a Writer double that fails on write terminates the
    // channel, keeps the first error, and never re-sends the prefix.
    // ------------------------------------------------------------------
    private static void testWriterFailureTerminatesChannel() {
        FaultyWriter out = new FaultyWriter(2);
        FragmentChannel ch = new FragmentChannel(out, Encoders.HTML_CONTENT, 4, 1 << 20);

        // 600 ampersands expand to 3000 encoded chars, forcing several
        // 1024-char buffer flushes to the underlying Writer.
        FragmentSlot big = ch.slot(1);
        FragmentChannel.SubmitResult buffered = big.append(repeat('&', 600));
        check(buffered.isAccepted(), "large fragment accepted into channel backlog: " + buffered);

        FragmentChannel.SubmitResult completed = big.complete();
        check(completed.status() == FragmentChannel.Status.CHANNEL_FAILED,
                "completion must report CHANNEL_FAILED after writer error: " + completed);
        check(ch.isFailed(), "channel must be marked failed");

        IOException first = ch.failure();
        check(first != null && "stub-write-failure".equals(first.getMessage()),
                "first error must be retained: " + first);
        int callsAtFailure = out.writeCalls;
        check(callsAtFailure >= 2, "failure should occur after buffer flushes, calls=" + callsAtFailure);
        check(out.sent.length() > 0, "prefix written before the failure must have been delivered once");

        // Every later operation is a distinct failed result and must not touch
        // the faulty Writer again (no retry, no re-sent prefix).
        check(ch.slot(2).append("more").status() == FragmentChannel.Status.CHANNEL_FAILED,
                "append after failure");
        check(ch.slot(2).complete().status() == FragmentChannel.Status.CHANNEL_FAILED,
                "complete after failure");
        check(ch.close() == FragmentChannel.CloseResult.FAILED,
                "close after failure must be FAILED");
        check(out.writeCalls == callsAtFailure,
                "no repeated writes after failure: calls=" + out.writeCalls
                        + " expected=" + callsAtFailure);
        check(out.closeCalls == 0, "failed channel must not close the caller's Writer");

        out.close();
        check(out.closeCalls == 1, "caller closes the faulty Writer");
        System.out.println("  ok: Writer failure ends channel, retains first error, no prefix resend");
    }

    // ------------------------------------------------------------------
    // A write failure can also surface at finalization: small fragments stay
    // in EncodedWriter's output buffer until close() drains the tail.
    // ------------------------------------------------------------------
    private static void testWriterFailureAtClose() {
        FaultyWriter out = new FaultyWriter(1); // fail on the first underlying write
        FragmentChannel ch = new FragmentChannel(out, Encoders.HTML_CONTENT, 4, 256);
        ch.slot(1).append("普通通知");
        FragmentChannel.SubmitResult done = ch.slot(1).complete();
        check(done.isAccepted(), "small fragment completes without overflow: " + done);
        check(out.writeCalls == 0, "small fragment stays buffered until close, calls=" + out.writeCalls);

        FragmentChannel.CloseResult result = ch.close();
        check(result == FragmentChannel.CloseResult.FAILED,
                "close must report FAILED when the tail write fails: " + result);
        check(ch.isFailed(), "channel marked failed after close error");
        IOException error = ch.failure();
        check(error != null && "stub-write-failure".equals(error.getMessage()),
                "close-time first error retained: " + error);

        int callsAtFailure = out.writeCalls;
        check(ch.close() == FragmentChannel.CloseResult.FAILED,
                "second close after failure stays FAILED");
        check(out.writeCalls == callsAtFailure, "close failure must not trigger retries");
        check(out.closeCalls == 0, "channel must not close the underlying Writer");

        out.close();
        check(out.closeCalls == 1, "caller closes the Writer after failure");
        System.out.println("  ok: Writer failure at close finalization is terminal");
    }

    // ------------------------------------------------------------------
    // Unicode surrogate pairs split across submissions must flow through the
    // channel's single encoder in original order; the encoder is not reset
    // per fragment.  Also covers the end-of-input tail for a lone surrogate.
    // ------------------------------------------------------------------
    private static void testSurrogatePairsSplitAcrossSubmissions() {
        StringWriter sink = new StringWriter();
        FragmentChannel ch = new FragmentChannel(sink, Encoders.HTML_CONTENT, 8, 4096);

        // Pair split across two append calls to the same slot.
        FragmentSlot s1 = ch.slot(1);
        check(s1.append("A\uD83D").isAccepted(), "high surrogate half submitted");
        check(s1.append("\uDE00B").isAccepted(), "low surrogate half submitted");
        check(s1.complete().isAccepted(), "slot1 complete");

        // Pair split across the boundary of two consecutive numbered slots:
        // slot 2 ends on the high surrogate, slot 3 starts with the low.
        FragmentSlot s2 = ch.slot(2);
        check(s2.append("中\uD83D").isAccepted(), "slot2 ends with high surrogate");
        check(s2.complete().isAccepted(), "slot2 complete (encoder keeps lookahead)");
        FragmentSlot s3 = ch.slot(3);
        check(s3.append("\uDE00文").isAccepted(), "slot3 starts with low surrogate");
        check(s3.complete().isAccepted(), "slot3 complete");

        check(ch.close() == FragmentChannel.CloseResult.FINISHED, "surrogate channel close");
        String got = sink.toString();
        String raw = "A\uD83D\uDE00B中\uD83D\uDE00文";
        String expected = Encode.forHtmlContent(raw);
        check(got.equals(expected),
                "split surrogate pairs must encode as the original string\n got="
                        + show(got) + "\n exp=" + show(expected));
        check(got.contains("\uD83D\uDE00"), "emoji code point intact after split submissions");
        check(!got.contains(" "), "valid split pairs must not become replacement spaces");

        // A trailing unpaired high surrogate is finalized by the close tail
        // (endOfInput processing), matching the one-shot encoder.
        StringWriter tailSink = new StringWriter();
        FragmentChannel tailChannel =
                new FragmentChannel(tailSink, Encoders.HTML_CONTENT, 4, 256);
        tailChannel.slot(1).append("尾\uD83D");
        tailChannel.slot(1).complete();
        check(tailChannel.close() == FragmentChannel.CloseResult.FINISHED, "tail channel close");
        String tailGot = tailSink.toString();
        String tailExpected = Encode.forHtmlContent("尾\uD83D");
        check(tailGot.equals(tailExpected),
                "encoder tail must finish pending sequence\n got=" + show(tailGot)
                        + " exp=" + show(tailExpected));
        check(tailGot.endsWith(" "), "unpaired trailing surrogate replaced at end of input");
        System.out.println("  ok: surrogate pairs split across submissions and slot boundaries");
    }

    // ------------------------------------------------------------------
    // Many threads submit numbered slots out of order; the assembled output
    // must equal the ordered one-shot encoding.
    // ------------------------------------------------------------------
    private static void testConcurrentOutOfOrderSubmissions() throws Exception {
        int workers = 8;
        int perWorker = 5;
        int total = workers * perWorker;
        List<String> fragments = new ArrayList<String>(total);
        for (int i = 1; i <= total; i++) {
            fragments.add("通知片段" + i + ": A&B<>😀" + i);
        }

        StringWriter sink = new StringWriter();
        FragmentChannel ch = new FragmentChannel(sink, Encoders.HTML_CONTENT, total + 4, 1 << 20);
        FragmentSlot[] slots = new FragmentSlot[total + 1];
        for (int i = 1; i <= total; i++) {
            slots[i] = ch.slot(i);
        }

        ExecutorService pool = Executors.newFixedThreadPool(workers);
        List<Future<?>> futures = new ArrayList<Future<?>>();
        for (int w = 0; w < workers; w++) {
            final int base = w * perWorker;
            futures.add(pool.submit(new Runnable() {
                public void run() {
                    for (int k = 1; k <= perWorker; k++) {
                        int id = base + k;
                        String text = fragments.get(id - 1);
                        int cut = text.length() / 2;
                        FragmentChannel.SubmitResult r1 = slots[id].append(text.substring(0, cut));
                        FragmentChannel.SubmitResult r2 = slots[id].append(text.substring(cut));
                        if (!r1.isAccepted() || !r2.isAccepted()) {
                            throw new AssertionError("concurrent append rejected slot " + id
                                    + ": " + r1 + " / " + r2);
                        }
                        FragmentChannel.SubmitResult rc = slots[id].complete();
                        if (!rc.isAccepted()) {
                            throw new AssertionError("concurrent complete rejected slot " + id + ": " + rc);
                        }
                    }
                }
            }));
        }
        for (Future<?> future : futures) {
            future.get();
        }
        pool.shutdown();
        pool.awaitTermination(10, TimeUnit.SECONDS);

        check(ch.close() == FragmentChannel.CloseResult.FINISHED, "concurrent channel close");
        String full = join(fragments);
        check(sink.toString().equals(Encode.forHtmlContent(full)),
                "concurrent out-of-order slots must assemble to ordered encoding");
        System.out.println("  ok: " + total + " slots submitted from " + workers + " threads");
    }

    // ------------------------------------------------------------------
    // Test harness helpers and Writer doubles.
    // ------------------------------------------------------------------

    /**
     * Runs a channel over the given fragments, obtaining slots 1..n and
     * submitting/completing them in {@code order}.  Each fragment may be split
     * into two append calls.
     */
    private static String exercise(String context, List<String> fragments, List<Integer> order,
            int maxSlots, int maxChars, boolean splitEach) {
        StringWriter sink = new StringWriter();
        FragmentChannel ch = new FragmentChannel(sink, context, maxSlots, maxChars);
        int n = fragments.size();
        FragmentSlot[] slots = new FragmentSlot[n + 1];
        for (int i = 1; i <= n; i++) {
            slots[i] = ch.slot(i);
        }
        for (int id : order) {
            String text = fragments.get(id - 1);
            if (splitEach && text.length() > 1) {
                int cut = text.length() / 2;
                FragmentChannel.SubmitResult first = slots[id].append(text.substring(0, cut));
                FragmentChannel.SubmitResult second = slots[id].append(text.substring(cut));
                check(first.isAccepted(), "chunk1 slot " + id + ": " + first);
                check(second.isAccepted(), "chunk2 slot " + id + ": " + second);
            } else {
                FragmentChannel.SubmitResult result = slots[id].append(text);
                check(result.isAccepted(), "append slot " + id + ": " + result);
            }
            FragmentChannel.SubmitResult completed = slots[id].complete();
            check(completed.isAccepted(), "complete slot " + id + ": " + completed);
        }
        FragmentChannel.CloseResult close = ch.close();
        check(close == FragmentChannel.CloseResult.FINISHED, "exercise close: " + close);
        return sink.toString();
    }

    /**
     * Feeds the same fragments through the original streaming
     * {@link EncodedWriter} API in order, for cross-version output parity.
     */
    private static String streamWithEncodedWriter(String context, List<String> fragments)
            throws IOException {
        StringWriter sink = new StringWriter();
        Encoder encoder = Encoders.forName(context);
        try (EncodedWriter writer = new EncodedWriter(sink, encoder)) {
            for (String fragment : fragments) {
                int cut = fragment.length() / 2;
                writer.write(fragment, 0, cut);
                writer.write(fragment, cut, fragment.length() - cut);
            }
        }
        return sink.toString();
    }

    private static List<Integer> reverseOrder(int n) {
        List<Integer> order = new ArrayList<Integer>(n);
        for (int i = n; i >= 1; i--) {
            order.add(Integer.valueOf(i));
        }
        return order;
    }

    private static String join(List<String> parts) {
        StringBuilder sb = new StringBuilder();
        for (String part : parts) {
            sb.append(part);
        }
        return sb.toString();
    }

    private static String repeat(char c, int count) {
        char[] array = new char[count];
        Arrays.fill(array, c);
        return new String(array);
    }

    private static String show(String value) {
        return '"' + value.replace("\\", "\\\\").replace("\n", "\\n")
                .replace("\r", "\\r").replace("\t", "\\t") + '"';
    }

    /**
     * Writer double that records everything written and counts close calls.
     */
    private static final class TrackingWriter extends Writer {
        final StringBuilder buffer = new StringBuilder();
        int closeCalls;

        @Override
        public void write(char[] cbuf, int off, int len) {
            buffer.append(cbuf, off, len);
        }

        @Override
        public void flush() {
            // no-op
        }

        @Override
        public void close() {
            closeCalls++;
        }

        @Override
        public String toString() {
            return buffer.toString();
        }
    }

    /**
     * Writer double that fails with an IOException on the n-th write call and
     * records write/close counts so retry behavior can be asserted.
     */
    private static final class FaultyWriter extends Writer {
        final StringBuilder sent = new StringBuilder();
        int writeCalls;
        int closeCalls;
        final int failOnCall;

        FaultyWriter(int failOnCall) {
            this.failOnCall = failOnCall;
        }

        @Override
        public void write(char[] cbuf, int off, int len) throws IOException {
            writeCalls++;
            if (writeCalls == failOnCall) {
                throw new IOException("stub-write-failure");
            }
            sent.append(cbuf, off, len);
        }

        @Override
        public void flush() {
            // no-op
        }

        @Override
        public void close() {
            closeCalls++;
        }
    }
}
