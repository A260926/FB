#include "Multi_Buffer.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

typedef blip_sample_t sample_t;

// Real (non-macro) check so the tests still verify behavior under -DNDEBUG.
static void check( bool condition, const char* what )
{
    if ( !condition )
    {
        std::fprintf(stderr, "check failed: %s\n", what);
        std::abort();
    }
}

// ---------------------------------------------------------------------------
// Original smoke test: real Blip_Buffer pulses on center and side channels.
// ---------------------------------------------------------------------------
static void original_pulse_test()
{
    Stereo_Buffer bus;
    check(!bus.set_sample_rate(48000), "set_sample_rate");
    bus.clock_rate(48000);
    Blip_Synth<blip_good_quality, 8192> synth;
    synth.volume(0.6);
    synth.offset(4, 4000, bus.center());
    synth.offset(9, 2000, bus.left());
    synth.offset(18, -2000, bus.left());
    synth.offset(23, -4000, bus.center());
    bus.left()->set_modified();
    bus.end_frame(64);
    sample_t output[128];
    check(bus.read_samples(output, 128) == 128, "original frame count");
    unsigned active = 0, asym = 0;
    for ( int i = 0; i < 128; i += 2 ) {
        active += output[i] != 0 || output[i + 1] != 0;
        asym += output[i] != output[i + 1];
    }
    check(active && asym, "original has active asymmetric stereo");
    std::printf("stereo bus frames=64 nonzero=%u asymmetric=%u\n", active, asym);
}

// ---------------------------------------------------------------------------
// Independent integer reference.
//
// Three plain Blip_Buffers are driven with the same offsets and frame timing,
// then every center sample is scaled per audible stereo frame by the same
// fixed-point (unit 256) pan gains and combined with the untouched sides.
// It shares no mixing code with Stereo_Buffer, so an exact match means the
// pan automation is pinned to PCM frames rather than call timing.
// ---------------------------------------------------------------------------
namespace {

const int kGainUnit = 256;

struct RefEvent {
    long frame;
    long duration;
    int  left_gain;
    int  right_gain;
};

struct RefGain { int left, right; };

RefGain reference_gain( const std::vector<RefEvent>& events, long frame )
{
    int gl = kGainUnit, gr = kGainUnit;
    for ( const RefEvent& e : events )
    {
        if ( frame < e.frame )
            break;
        if ( e.duration == 0 )
        {
            gl = e.left_gain;
            gr = e.right_gain;
            continue;
        }
        long step = frame - e.frame;
        if ( step > e.duration )
            step = e.duration;
        gl = gl + (e.left_gain  - gl) * step / e.duration;
        gr = gr + (e.right_gain - gr) * step / e.duration;
    }
    return { gl, gr };
}

sample_t saturate( int32_t v )
{
    if ( (int16_t) v != v )
        v = 0x7FFF - (v >> 24);
    return (sample_t) v;
}

// Three independent Blip_Buffers, read out one raw mono sample per frame each.
struct ReferenceBus {
    Blip_Buffer center, left, right;

    void setup()
    {
        check(!center.set_sample_rate(48000), "ref center rate");
        check(!left.set_sample_rate(48000),   "ref left rate");
        check(!right.set_sample_rate(48000),  "ref right rate");
        center.clock_rate(48000);
        left.clock_rate(48000);
        right.clock_rate(48000);
    }
    void end_frame( blip_time_t t )
    {
        center.end_frame(t);
        left.end_frame(t);
        right.end_frame(t);
    }

    // Read unclamped values through the documented raw reader, matching the
    // point where Stereo_Buffer scales and saturates the summed channels.
    static std::vector<int> read_raw( Blip_Buffer& buf )
    {
        long frames = buf.samples_avail();
        std::vector<int> raw(frames);
        Blip_Reader reader;
        int bass = reader.begin(buf);
        for ( long i = 0; i < frames; ++i )
        {
            raw[i] = (int) reader.read();
            reader.next(bass);
        }
        reader.end(buf);
        buf.remove_samples(frames);
        return raw;
    }

    std::vector<sample_t> render( const std::vector<RefEvent>& events )
    {
        std::vector<int> c = read_raw(center);
        std::vector<int> l = read_raw(left);
        std::vector<int> r = read_raw(right);
        long frames = (long) c.size();

        std::vector<sample_t> out(frames * 2);
        for ( long f = 0; f < frames; ++f )
        {
            RefGain g = reference_gain(events, f);
            int32_t cl = (int32_t) ((int64_t) c[f] * g.left  >> 8);
            int32_t cr = (int32_t) ((int64_t) c[f] * g.right >> 8);
            int32_t lv = f < (long) l.size() ? l[f] : 0;
            int32_t rv = f < (long) r.size() ? r[f] : 0;
            out[2 * f]     = saturate(cl + lv);
            out[2 * f + 1] = saturate(cr + rv);
        }
        return out;
    }
};

// Same synthesis script for both implementations.
template<class Synth>
void synthesize( Synth& synth, Blip_Buffer* c, Blip_Buffer* l, Blip_Buffer* r )
{
    synth.offset(4, 4000, c);
    synth.offset(9, 2000, l);
    synth.offset(18, -2000, l);
    synth.offset(23, -4000, c);
    synth.offset(90, 1500, r);
}

const long kTotalFrames = 192;

// Pan events for the script: A lands inside the first generated-but-unread
// edge, B and C span later end_frame() calls.
const RefEvent kEventA = {  60,  8,  64, 448 };
const RefEvent kEventB = { 100,  4, 192, 128 };
const RefEvent kEventC = { 130,  0,   0, 256 };

Stereo_Buffer::Pan_Event to_bus_event( const RefEvent& e )
{
    return { e.frame, e.duration, e.left_gain, e.right_gain };
}

std::vector<sample_t> run_stereo_bus( const std::vector<long>& chunk_sizes,
        bool with_pan )
{
    Stereo_Buffer bus;
    check(!bus.set_sample_rate(48000), "bus rate");
    bus.clock_rate(48000);
    Blip_Synth<blip_good_quality, 8192> synth;
    synth.volume(0.6);

    synthesize(synth, bus.center(), bus.left(), bus.right());

    bus.end_frame(64);                // frames 0..63 now audible
    if ( with_pan )
    {
        // Scheduled while frames 0..63 already exist but none are read.
        check(!bus.add_pan_event(to_bus_event(kEventA)), "edge event A");
    }
    bus.end_frame(64);                // frames 64..127
    if ( with_pan )
        check(!bus.add_pan_event(to_bus_event(kEventB)), "event B");

    // end_frame() latches the modified channels, so mark all three before the
    // final frame: every drained chunk then takes the stereo mix path.
    bus.center()->set_modified();
    bus.left()->set_modified();
    bus.right()->set_modified();
    bus.end_frame(64);                // frames 128..191
    if ( with_pan )
        check(!bus.add_pan_event(to_bus_event(kEventC)), "zero-cut event C");

    std::vector<sample_t> out;
    size_t next = 0;
    while ( bus.samples_avail() > 0 )
    {
        long want = chunk_sizes[next % chunk_sizes.size()];
        ++next;
        long n = std::min(want, bus.samples_avail());
        std::vector<sample_t> block(n);
        long got = bus.read_samples(block.data(), n); // interleaved samples
        check(got == n, "read returned requested chunk");
        out.insert(out.end(), block.begin(), block.end());
    }
    check((long) (out.size() / 2) == kTotalFrames, "total stereo frames");
    return out;
}

std::vector<sample_t> run_reference( bool with_pan )
{
    ReferenceBus ref;
    ref.setup();
    Blip_Synth<blip_good_quality, 8192> synth;
    synth.volume(0.6);
    synthesize(synth, &ref.center, &ref.left, &ref.right);
    ref.end_frame(64);
    ref.end_frame(64);
    ref.end_frame(64);

    std::vector<RefEvent> events;
    if ( with_pan )
        events = { kEventA, kEventB, kEventC };
    return ref.render(events);
}

void expect_equal( const std::vector<sample_t>& a,
        const std::vector<sample_t>& b, const char* label )
{
    check(a.size() == b.size(), "size equality");
    for ( size_t i = 0; i < a.size(); ++i )
    {
        if ( a[i] != b[i] )
        {
            std::fprintf(stderr,
                    "%s mismatch at interleaved sample %zu (frame %zu): %d != %d\n",
                    label, i, i / 2, (int) a[i], (int) b[i]);
            std::abort();
        }
    }
}

// ---------------------------------------------------------------------------
// Queue validation: past frames and overlapping transitions are refused, the
// generated-but-unread edge is accepted, and clear() forgets old events.
// ---------------------------------------------------------------------------
static void rejection_and_clear_test()
{
    Stereo_Buffer bus;
    check(!bus.set_sample_rate(48000), "reject-test rate");
    bus.clock_rate(48000);
    bus.end_frame(64);

    // Frames 0..31 leave the buffer; they and anything earlier are closed.
    sample_t drained[64];
    check(bus.read_samples(drained, 64) == 64, "drain 32 frames");

    check(bus.add_pan_event({ 16, 4, 0, 256 }) != 0,  "reject already-read frame");
    check(!bus.add_pan_event({ 32, 8, 64, 256 }),     "accept first unread frame");
    check(bus.add_pan_event({ 35, 2, 0, 0 }) != 0,    "reject overlap inside [32,40]");
    check(bus.add_pan_event({ 40, 0, 0, 0 }) != 0,    "reject event on owned end frame");
    check(!bus.add_pan_event({ 41, 0, 0, 256 }),      "accept adjacent frame");
    check(bus.add_pan_event({ 41, 5, 0, 256 }) != 0,  "reject overlap on owned frame");
    check(bus.add_pan_event({ 50, -1, 0, 0 }) != 0,   "reject negative duration");

    // clear() must reset both the frame origin and the event queue.
    bus.clear();
    check(!bus.add_pan_event({ 0, 4, 0, 256 }), "accept event at fresh origin");
    bus.clear();
    bus.end_frame(32);
    sample_t after_clear[64];
    check(bus.read_samples(after_clear, 64) == 64, "read after clear");

    // With the queue wiped, output must match a bus that never saw events.
    Stereo_Buffer pristine;
    check(!pristine.set_sample_rate(48000), "pristine rate");
    pristine.clock_rate(48000);
    pristine.end_frame(32);
    sample_t clean[64];
    check(pristine.read_samples(clean, 64) == 64, "pristine read");
    for ( int i = 0; i < 64; ++i )
        check(after_clear[i] == clean[i], "clear leaves no pan residue");
}

// Center-only path: no side channels active, the two outputs still get their
// own pan tap of the center stream.
static void mono_pan_test()
{
    Stereo_Buffer bus;
    check(!bus.set_sample_rate(48000), "mono-pan rate");
    bus.clock_rate(48000);
    Blip_Synth<blip_good_quality, 8192> synth;
    synth.volume(0.6);
    synth.offset(4, 4000, bus.center());
    synth.offset(23, -4000, bus.center());
    bus.end_frame(32);
    check(!bus.add_pan_event({ 8, 8, 0, 256 }), "mono pan event"); // left fades out

    ReferenceBus ref;
    ref.setup();
    Blip_Synth<blip_good_quality, 8192> ref_synth;
    ref_synth.volume(0.6);
    ref_synth.offset(4, 4000, &ref.center);
    ref_synth.offset(23, -4000, &ref.center);
    ref.end_frame(32);
    std::vector<sample_t> expect = ref.render({ { 8, 8, 0, 256 } });

    sample_t got[64];
    check(bus.read_samples(got, 64) == 64, "mono pan read");
    for ( int i = 0; i < 64; ++i )
        check(got[i] == expect[i], "mono pan matches reference");
    // First transition frame keeps the old gain: sides still equal.
    check(got[2 * 8] == got[2 * 8 + 1], "first frame keeps old gain");
    // End frame (frame + duration) reaches the new gain: left tap is silent.
    check(got[2 * 16] == 0 && got[2 * 16 + 1] == expect[2 * 16 + 1],
            "end frame reaches new gain");
}

// Zero-length transition cuts exactly on its frame, and a queued event must
// not change anything while only a side channel is sounding.
static void zero_cut_and_side_tail_test()
{
    Stereo_Buffer cut;
    check(!cut.set_sample_rate(48000), "zero-cut rate");
    cut.clock_rate(48000);
    Blip_Synth<blip_good_quality, 8192> s;
    s.volume(0.6);
    s.offset(4, 4000, cut.center());
    cut.end_frame(32);
    check(!cut.add_pan_event({ 10, 0, 0, 256 }), "zero-cut event"); // mute left
    sample_t out[64];
    check(cut.read_samples(out, 64) == 64, "zero-cut read");
    check(out[2 * 9] != 0, "frame before cut keeps old gain");
    check(out[2 * 10] == 0 && out[2 * 10 + 1] != 0, "cut frame uses new gain");

    Stereo_Buffer side, side_plain;
    check(!side.set_sample_rate(48000),       "side rate");
    check(!side_plain.set_sample_rate(48000), "side-plain rate");
    side.clock_rate(48000);
    side_plain.clock_rate(48000);
    Blip_Synth<blip_good_quality, 8192> s1, s2;
    s1.volume(0.6);
    s2.volume(0.6);
    s1.offset(9, 2000, side.left());
    s2.offset(9, 2000, side_plain.left());
    side.left()->set_modified();
    side_plain.left()->set_modified();
    check(!side.add_pan_event({ 4, 6, 0, 256 }), "side-tail pan event");
    side.end_frame(32);
    side_plain.end_frame(32);
    sample_t a[64], b[64];
    check(side.read_samples(a, 64) == 64,       "side read");
    check(side_plain.read_samples(b, 64) == 64, "side-plain read");
    for ( int i = 0; i < 64; ++i )
        check(a[i] == b[i], "side-only output unaffected by pan");
}

} // namespace

int main()
{
    original_pulse_test();

    // Two different interleaved drain patterns must produce the same PCM,
    // and both must match the independent integer reference exactly.
    const std::vector<long> chunks_a = { 64, 64, 64, 128 };
    const std::vector<long> chunks_b = { 16, 48, 80, 32, 96 };

    const std::vector<sample_t> panned_a = run_stereo_bus(chunks_a, true);
    const std::vector<sample_t> panned_b = run_stereo_bus(chunks_b, true);
    const std::vector<sample_t> panned_ref = run_reference(true);
    expect_equal(panned_a, panned_b, "chunk-size invariance");
    expect_equal(panned_a, panned_ref, "panned reference");

    // No events queued: old output must remain sample-for-sample identical.
    const std::vector<sample_t> plain_a = run_stereo_bus(chunks_a, false);
    const std::vector<sample_t> plain_b = run_stereo_bus(chunks_b, false);
    const std::vector<sample_t> plain_ref = run_reference(false);
    expect_equal(plain_a, plain_b, "plain chunk-size invariance");
    expect_equal(plain_a, plain_ref, "plain reference");

    rejection_and_clear_test();
    mono_pan_test();
    zero_cut_and_side_tail_test();

    std::printf("pan queue: chunk patterns and integer reference agree on %zu "
            "interleaved samples; rejection and clear/reuse tests passed\n",
            panned_a.size());
    return 0;
}
