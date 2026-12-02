"use strict";

// Frame-accurate Tape cut verification. Runs on plain Node with no npm
// packages, browser or audio device:
//   node test/scissor.js
var assert = require("node:assert/strict");

var entries = [
    [ "src modules (test/timbre.debug.js)", require("./timbre.debug.js") ],
    [ "bundled timbre.dev.js",              require("../timbre.dev.js") ]
];

var OUTPUT_RATE = 44100;
var LEGACY_RATE = 48000;

function makeData(n, scale, offset) {
    // Every frame is different; scale/offset chosen to be exactly
    // representable in Float32 so frame-by-frame comparison is bit-exact.
    var buf = new Float32Array(n);
    for (var i = 0; i < n; i++) {
        buf[i] = offset + (i + 1) * scale;
    }
    return buf;
}

function render(tape, rate, frames) {
    return new timbre.modules.Scissor.TapeStream(tape, rate).fetch(frames);
}

// Fetch the same tape through many real-time-style block sizes and compare
// every chunk against the one-shot offline render.
function renderChunked(tape, rate, totalFrames, sizes) {
    var stream = new timbre.modules.Scissor.TapeStream(tape, rate);
    var chunks = [];
    var pos = 0, k = 0;
    while (pos < totalFrames) {
        var n = Math.min(sizes[k % sizes.length], totalFrames - pos);
        chunks.push(stream.fetch(n));
        pos += n;
        k++;
    }
    return chunks;
}

function sameChannel(actual, expected) {
    assert.ok(actual instanceof timbre.fn.SignalArray,
        "output must keep the floating-point SignalArray format");
    assert.equal(actual.length, expected.length);
    for (var i = 0; i < expected.length; i++) {
        assert.equal(actual[i], expected[i], "frame " + i + " differs");
    }
}

function runSuite(label, T, supportTapeNode) {
    var Scissor    = T.modules.Scissor;
    var Tape       = Scissor.Tape;
    var Fragment   = Scissor.Fragment;
    var TapeStream = Scissor.TapeStream;

    // --- two source buffers, a few dozen frames each, all frames unique --
    var dataA = makeData(48, 0.125, 0);          // 48 unique frames
    var dataB = makeData(36, 0.0625, 10);        // 36 unique frames
    assert.equal(new Set(dataA).size, dataA.length);
    assert.equal(new Set(dataB).size, dataB.length);
    assert.notEqual(dataA[7], dataB[7]);

    function fragment(buf, rate, startSec, durSec, reverse, pitch, pan) {
        return new Fragment({ buffer: [ buf ], samplerate: rate },
                            startSec, durSec, reverse, pitch, false, pan);
    }

    // Mixed tape: forward + reversed + pitch-shifted (speed change, no
    // time-stretch mode) fragments from two different source samplerates.
    var tape = new Tape();
    tape.add_fragments([
        fragment(dataA, 48000,       0, 10 / 48000, false, 100, 50),
        fragment(dataA, 48000, 10 / 48000, 12 / 48000, true,  100, 50),
        fragment(dataA, 48000, 22 / 48000, 10 / 48000, false, 200, 50),
        fragment(dataB, 32000,       0,  8 / 32000, false, 100, 50),
        fragment(dataB, 32000,  8 / 32000,  6 / 32000, true,  150, 50),
        fragment(dataA, 48000, 32 / 48000,  8 / 48000, false, 100, 100)
    ]);

    var totalFrames = tape.frameCount(OUTPUT_RATE);
    assert.ok(totalFrames > 30);

    // Fragment boundaries land on fractional output-frame positions in
    // source time; the cut must keep the actual read-head phase instead of
    // snapping each fragment to its forward source sample 0.
    var boundary = 0;
    var boundaryFrames = tape.fragments.slice(0, -1).map(function(f) {
        boundary += f.frameCount(OUTPUT_RATE);
        return boundary;
    });
    assert.ok(tape.fragments.some(function(f) {
        var frames = f.duration() * OUTPUT_RATE;
        return Math.abs(frames - Math.round(frames)) > 1e-9;
    }), "fixture must contain fractional fragment boundaries");

    // Reference: what is heard on the timeline, rendered in one pass.
    var full = render(tape, OUTPUT_RATE, totalFrames);
    assert.equal(full[0].length, totalFrames);

    // ------------------------------------------------------------------
    // 1. Real-time chunked fetch uses the same frame coordinates as the
    //    one-shot offline render, across many block sizes.
    // ------------------------------------------------------------------
    var sizes = [ 1, 2, 3, 5, 7, 13, 31, 64, 128 ];
    var chunks = renderChunked(tape, OUTPUT_RATE, totalFrames, sizes);
    var pos = 0;
    chunks.forEach(function(chunk) {
        sameChannel(chunk[0], full[0].subarray(pos, pos + chunk[0].length));
        sameChannel(chunk[1], full[1].subarray(pos, pos + chunk[1].length));
        pos += chunk[0].length;
    });
    assert.equal(pos, totalFrames);

    // ------------------------------------------------------------------
    // 2. exportPCM (public offline export) equals the timeline render.
    // ------------------------------------------------------------------
    var exported = tape.exportPCM(OUTPUT_RATE);
    assert.equal(exported.samplerate, OUTPUT_RATE);
    sameChannel(exported.buffer[0], full[0]);
    sameChannel(exported.buffer[1], full[1]);
    assert.ok(exported.buffer[0] instanceof T.fn.SignalArray);

    // ------------------------------------------------------------------
    // 3. Half-open frame windows, frame by frame, including empty windows,
    //    out-of-range clamping, full window and fractional boundaries.
    // ------------------------------------------------------------------
    var windows = [
        [ 0, 0 ],                 // empty window at the head
        [ 3, 3 ],                 // empty window in the middle
        [ 0, totalFrames ],       // whole tape
        [ 0, totalFrames + 10 ],  // end clamped
        [ totalFrames - 2, totalFrames + 5 ], // clamped tail
        [ totalFrames + 1, totalFrames + 9 ], // fully past the end -> empty
        [ 2, 7 ], [ 5, 19 ], [ 11, 11 ], [ 0, 1 ], [ totalFrames - 1, totalFrames ]
    ];
    // Windows straddling every (fractional) fragment boundary.
    boundaryFrames.forEach(function(b) {
        var r = Math.round(b);
        windows.push([ r - 2, r + 2 ]);
        windows.push([ r, r + 1 ]);           // the boundary frame itself
        windows.push([ Math.floor(b), Math.ceil(b) + 1 ]);
    });
    // Deterministic pseudo-random windows.
    var seed = 7;
    for (var k = 0; k < 24; k++) {
        seed = (seed * 1103515245 + 12345) & 0x7fffffff;
        var s = seed % totalFrames;
        seed = (seed * 1103515245 + 12345) & 0x7fffffff;
        var e = s + (seed % (totalFrames - s));
        windows.push([ s, Math.max(e, s + 1) ]);
    }

    windows.forEach(function(w) {
        var s = Math.max(0, w[0]);
        var e = Math.min(totalFrames, w[1]);
        var expectedLen = Math.max(0, e - s);

        var cut = tape.sliceFrames(OUTPUT_RATE, w[0], w[1]);
        assert.ok(cut instanceof Tape);
        assert.equal(cut.frameCount(OUTPUT_RATE), expectedLen,
            "window " + w + " length");

        var got = render(cut, OUTPUT_RATE, cut.frameCount(OUTPUT_RATE));
        sameChannel(got[0], full[0].subarray(s, e));
        sameChannel(got[1], full[1].subarray(s, e));

        // The frame-mode overload of the legacy method must agree.
        var cutViaSlice = tape.slice(w[0], w[1] - w[0], OUTPUT_RATE);
        var gotViaSlice = render(cutViaSlice, OUTPUT_RATE,
                                 cutViaSlice.frameCount(OUTPUT_RATE));
        sameChannel(gotViaSlice[0], full[0].subarray(s, e));
        sameChannel(gotViaSlice[1], full[1].subarray(s, e));

        // Public offline export of the same window.
        var gotExport = tape.exportPCM(OUTPUT_RATE, w[0], w[1]);
        sameChannel(gotExport.buffer[0], full[0].subarray(s, e));
        sameChannel(gotExport.buffer[1], full[1].subarray(s, e));
    });

    // Half-openness: extending the window by one frame adds exactly that
    // one timeline frame, nothing else.
    var a = tape.sliceFrames(OUTPUT_RATE, 4, 9);
    var b = tape.sliceFrames(OUTPUT_RATE, 4, 10);
    assert.equal(b.frameCount(OUTPUT_RATE) - a.frameCount(OUTPUT_RATE), 1);
    var rb = render(b, OUTPUT_RATE, b.frameCount(OUTPUT_RATE));
    assert.equal(rb[0][rb[0].length - 1], full[0][9]);

    // Exhaustive sweep: every possible half-open window, rendered both in
    // one shot and through real-time-style varying block sizes.
    for (var ws = 0; ws <= totalFrames; ws++) {
        for (var we = ws; we <= totalFrames; we++) {
            var sweepCut = tape.sliceFrames(OUTPUT_RATE, ws, we);
            var sweepLen = we - ws;
            assert.equal(sweepCut.frameCount(OUTPUT_RATE), sweepLen);
            var sweepGot = render(sweepCut, OUTPUT_RATE, sweepLen);
            sameChannel(sweepGot[0], full[0].subarray(ws, we));
            sameChannel(sweepGot[1], full[1].subarray(ws, we));

            if (sweepLen > 0) {
                var sweepChunks = renderChunked(sweepCut, OUTPUT_RATE, sweepLen,
                                                [ 1, 2, 3, 5, 8 ]);
                var cp = 0;
                sweepChunks.forEach(function(chunk) {
                    sameChannel(chunk[0], full[0].subarray(ws + cp, ws + cp + chunk[0].length));
                    sameChannel(chunk[1], full[1].subarray(ws + cp, ws + cp + chunk[1].length));
                    cp += chunk[0].length;
                });
                assert.equal(cp, sweepLen);
            }
        }
    }

    // ------------------------------------------------------------------
    // 4. Reversed fragments keep their source read-head phase: the first
    //    frame of a cut inside a reversed region must be the timeline
    //    frame heard there, not the forward source position.
    // ------------------------------------------------------------------
    var reversedStart = tape.fragments[0].frameCount(OUTPUT_RATE);
    var revCut = tape.sliceFrames(OUTPUT_RATE, reversedStart + 2, reversedStart + 6);
    assert.ok(revCut.fragments.some(function(f) { return f.reverse; }),
        "cut must preserve the reverse flag");
    var revGot = render(revCut, OUTPUT_RATE, revCut.frameCount(OUTPUT_RATE));
    sameChannel(revGot[0], full[0].subarray(reversedStart + 2, reversedStart + 6));
    // Explicitly different from the forward (buggy) first source sample.
    assert.notEqual(revGot[0][0], dataA[0] * 0.5);

    var wholeReverse = tape.reverse();
    var revFull = render(wholeReverse, OUTPUT_RATE,
                         wholeReverse.frameCount(OUTPUT_RATE));
    var revWindow = wholeReverse.sliceFrames(OUTPUT_RATE, 4, 15);
    sameChannel(render(revWindow, OUTPUT_RATE, revWindow.frameCount(OUTPUT_RATE))[0],
                revFull[0].subarray(4, 15));

    // ------------------------------------------------------------------
    // 5. Two-step cutting equals one cut over the composed window. This
    //    guards against the sub-sample drift on the second cut.
    // ------------------------------------------------------------------
    var nested = [
        [ 3, 25, 0, 9 ],
        [ 3, 25, 4, 22 ],
        [ 1, totalFrames - 1, 2, totalFrames - 4 ],
        [ reversedStart, reversedStart + 9, 1, 8 ], // starts inside reversed part
        [ 6, 20, 7, 7 ],                            // empty inner window
        [ 0, totalFrames, 0, totalFrames ]
    ];
    nested.forEach(function(c) {
        var outer = tape.sliceFrames(OUTPUT_RATE, c[0], c[1]);
        var twice = outer.sliceFrames(OUTPUT_RATE, c[2], c[3]);
        var once  = tape.sliceFrames(OUTPUT_RATE, c[0] + c[2], c[0] + c[3]);

        assert.equal(twice.frameCount(OUTPUT_RATE), once.frameCount(OUTPUT_RATE));
        var gotTwice = render(twice, OUTPUT_RATE, twice.frameCount(OUTPUT_RATE));
        var gotOnce  = render(once,  OUTPUT_RATE, once.frameCount(OUTPUT_RATE));
        sameChannel(gotTwice[0], gotOnce[0]);
        sameChannel(gotTwice[1], gotOnce[1]);

        var es = c[0] + c[2], ee = c[0] + c[3];
        sameChannel(gotTwice[0], full[0].subarray(es, ee));
    });

    // Exhaustive two-cut sweep over every outer window with a spread of
    // inner windows, including empty inner windows and boundary cuts.
    var innerOffsets = [ 0, 1, 2, 3, 5 ];
    for (var os2 = 0; os2 <= totalFrames; os2++) {
        for (var oe2 = os2; oe2 <= totalFrames; oe2++) {
            var outer2 = tape.sliceFrames(OUTPUT_RATE, os2, oe2);
            var outerLen = oe2 - os2;
            for (var ii = 0; ii < innerOffsets.length; ii++) {
                for (var ij = 0; ij < innerOffsets.length; ij++) {
                    var is2 = Math.min(innerOffsets[ii], outerLen);
                    var ie2 = Math.min(is2 + innerOffsets[ij], outerLen);
                    var twice2 = outer2.sliceFrames(OUTPUT_RATE, is2, ie2);
                    var once2  = tape.sliceFrames(OUTPUT_RATE, os2 + is2, os2 + ie2);
                    assert.equal(twice2.frameCount(OUTPUT_RATE), ie2 - is2);
                    var g2 = render(twice2, OUTPUT_RATE, twice2.frameCount(OUTPUT_RATE));
                    sameChannel(g2[0], full[0].subarray(os2 + is2, os2 + ie2));
                    sameChannel(g2[0],
                        render(once2, OUTPUT_RATE, once2.frameCount(OUTPUT_RATE))[0]);
                }
            }
        }
    }

    // ------------------------------------------------------------------
    // 6. Cutting is metadata-only: no PCM is rendered into a new array and
    //    the fragments keep pointing at the original source buffers.
    // ------------------------------------------------------------------
    var SignalArray = T.fn.SignalArray;
    var allocations = 0;
    function SpySignalArray(n) { SignalArray.call(this, n); allocations++; }
    SpySignalArray.prototype = Object.create(SignalArray.prototype);
    T.fn.SignalArray = SpySignalArray;
    try {
        var metaCut = tape.sliceFrames(OUTPUT_RATE, 2, totalFrames - 2);
        metaCut.sliceFrames(OUTPUT_RATE, 1, 5);
        tape.slice(2, 4, OUTPUT_RATE);
    } finally {
        T.fn.SignalArray = SignalArray;
    }
    assert.equal(allocations, 0, "cutting must not allocate PCM arrays");
    metaCut.fragments.forEach(function(f) {
        assert.ok(f.buffer === dataA || f.buffer === dataB,
            "cut fragments must reference the original source buffers");
    });

    // ------------------------------------------------------------------
    // 7. Legacy seconds-based slicing still works and stays sample-exact
    //    against the timeline render at an integer-frame rate.
    // ------------------------------------------------------------------
    var legacyFrames = tape.frameCount(LEGACY_RATE);
    var legacyFull = render(tape, LEGACY_RATE, legacyFrames);
    var secStart = 3 / LEGACY_RATE, secLength = 20 / LEGACY_RATE;
    var secCut = tape.slice(secStart, secLength);
    assert.ok(secCut instanceof Tape);
    var secGot = render(secCut, LEGACY_RATE, secCut.frameCount(LEGACY_RATE));
    sameChannel(secGot[0], legacyFull[0].subarray(3, 23));
    sameChannel(secGot[1], legacyFull[1].subarray(3, 23));
    assert.equal(secCut.cut, secCut.slice);

    // ------------------------------------------------------------------
    // 7b. Frame cuts at other output samplerates, including rates below
    //     both source rates and one equal to a source rate. A fragment
    //     clipped at one rate must ignore that rate-specific geometry when
    //     rendered or re-cut at another rate (no stale read-head phase).
    // ------------------------------------------------------------------
    [ 8000, 22050, 32000, 48000 ].forEach(function(rate) {
        var rateTotal = tape.frameCount(rate);
        var rateFull = render(tape, rate, rateTotal);
        for (var rs = 0; rs <= rateTotal; rs += Math.max(1, (rateTotal / 7)|0)) {
            for (var re = rs; re <= rateTotal; re += Math.max(1, (rateTotal / 5)|0)) {
                var rateCut = tape.sliceFrames(rate, rs, re);
                assert.equal(rateCut.frameCount(rate), re - rs);
                var rateGot = render(rateCut, rate, rateCut.frameCount(rate));
                sameChannel(rateGot[0], rateFull[0].subarray(rs, re));
                sameChannel(rateGot[1], rateFull[1].subarray(rs, re));

                var rateExport = tape.exportPCM(rate, rs, re);
                sameChannel(rateExport.buffer[0], rateFull[0].subarray(rs, re));
            }
        }

        // Re-cut and re-render a window originally produced at OUTPUT_RATE
        // while operating entirely at `rate`.
        var foreign = tape.sliceFrames(OUTPUT_RATE, 4, totalFrames - 3);
        var foreignTotal = foreign.frameCount(rate);
        var foreignFull = render(foreign, rate, foreignTotal);
        var foreignCut = foreign.sliceFrames(rate, 2, foreignTotal - 2);
        sameChannel(render(foreignCut, rate, foreignCut.frameCount(rate))[0],
                    foreignFull[0].subarray(2, foreignTotal - 2));
    });

    // ------------------------------------------------------------------
    // 8. Pan survives cutting (last fragment is hard-right).
    // ------------------------------------------------------------------
    var panStart = 0;
    for (var pf = 0; pf < tape.fragments.length - 1; pf++) {
        panStart += tape.fragments[pf].frameCount(OUTPUT_RATE);
    }
    var panCut = tape.sliceFrames(OUTPUT_RATE, panStart + 1, panStart + 4);
    var panGot = render(panCut, OUTPUT_RATE, panCut.frameCount(OUTPUT_RATE));
    for (var pi = 0; pi < panGot[0].length; pi++) {
        assert.equal(panGot[0][pi], 0, "left channel of hard-right pan must be silent");
        assert.equal(panGot[1][pi], full[1][panStart + 1 + pi]);
    }

    // ------------------------------------------------------------------
    // 9. Empty tape and empty windows.
    // ------------------------------------------------------------------
    var empty = new Tape();
    assert.equal(empty.frameCount(OUTPUT_RATE), 0);
    var emptyExport = empty.exportPCM(OUTPUT_RATE);
    assert.equal(emptyExport.buffer[0].length, 0);
    assert.equal(emptyExport.buffer[1].length, 0);
    assert.equal(empty.sliceFrames(OUTPUT_RATE, 0, 10).frameCount(OUTPUT_RATE), 0);
    var emptyFetched = new TapeStream(empty, OUTPUT_RATE).fetch(8);
    assert.equal(emptyFetched[0].length, 8);
    for (var ei = 0; ei < 8; ei++) {
        assert.equal(emptyFetched[0][ei], 0);
        assert.equal(emptyFetched[1][ei], 0);
    }
    assert.throws(function() { tape.sliceFrames(0, 0, 1); });
    assert.throws(function() { tape.sliceFrames(NaN, 0, 1); });
    assert.equal(tape.sliceFrames(OUTPUT_RATE, -10, 2).frameCount(OUTPUT_RATE), 2);

    // Floating-point boundary: duration*rate computes to 1.9999999999999998,
    // but the stream's range-exit logic emits two frames. frameCount() must
    // agree with the stream rather than rounding the formula.
    var boundaryTape = new Tape();
    boundaryTape.add_fragment(fragment(dataB, 22050, 9 / 22050, 6 / 22050, true, 300, 50));
    var boundaryFrag = boundaryTape.fragments[0];
    assert.ok(boundaryFrag.duration() * 22050 < 2); // the FP trap itself
    assert.equal(boundaryFrag.frameCount(22050), 2);
    var boundaryRendered = render(boundaryTape, 22050, 2);
    assert.equal(boundaryRendered[0].length, 2);
    assert.equal(boundaryTape.frameCount(22050), 2);

    // ------------------------------------------------------------------
    // 10. getBuffer() keeps its old default and accepts an explicit rate.
    // ------------------------------------------------------------------
    var defaultBuffer = tape.getBuffer();
    assert.equal(defaultBuffer.samplerate, tape.fragments[0].samplerate);
    sameChannel(defaultBuffer.buffer[0],
        tape.exportPCM(tape.fragments[0].samplerate).buffer[0]);
    var ratedBuffer = tape.getBuffer(OUTPUT_RATE);
    assert.equal(ratedBuffer.samplerate, OUTPUT_RATE);
    sameChannel(ratedBuffer.buffer[0], full[0]);

    // ------------------------------------------------------------------
    // 11. User-style construction (slice/reverse/pitch/concat) round-trips.
    // ------------------------------------------------------------------
    var srcA = new Scissor({ samplerate: 48000, buffer: [ dataA ] });
    var userTape = srcA.slice(0, 12 / 48000)
        .concat(srcA.slice(12 / 48000, 8 / 48000).reverse())
        .concat(srcA.slice(20 / 48000, 8 / 48000).pitch(200));
    var userFull = render(userTape, 48000, userTape.frameCount(48000));
    var userCut = userTape.sliceFrames(48000, 5, 18);
    sameChannel(render(userCut, 48000, userCut.frameCount(48000))[0],
                userFull[0].subarray(5, 18));

    // ------------------------------------------------------------------
    // 12. The reported workflow end to end: two interview takes with
    //     reversed and sped-up transitions, mixed source samplerates,
    //     followed by two successive cuts and an offline export.
    // ------------------------------------------------------------------
    var take1 = makeData(40, 0.03125, 1);
    var take2 = makeData(32, 0.046875, 3);
    var interviewA = new Scissor({ samplerate: 48000, buffer: [ take1 ] });
    var interviewB = new Scissor({ samplerate: 32000, buffer: [ take2 ] });
    var edited = interviewA.slice(0, 16 / 48000)
        .concat(interviewA.slice(16 / 48000, 12 / 48000).reverse())
        .concat(interviewA.slice(28 / 48000, 12 / 48000).pitch(200))
        .concat(interviewB.slice(0, 14 / 32000));
    var editedN = edited.frameCount(OUTPUT_RATE);
    var editedFull = render(edited, OUTPUT_RATE, editedN);

    var firstCut  = edited.sliceFrames(OUTPUT_RATE, 3, editedN - 4);
    var secondCut = firstCut.sliceFrames(OUTPUT_RATE, 2, firstCut.frameCount(OUTPUT_RATE) - 1);
    var composedCut = edited.sliceFrames(OUTPUT_RATE, 5, editedN - 5);

    assert.equal(secondCut.frameCount(OUTPUT_RATE), composedCut.frameCount(OUTPUT_RATE));
    sameChannel(render(secondCut, OUTPUT_RATE, secondCut.frameCount(OUTPUT_RATE))[0],
                render(composedCut, OUTPUT_RATE, composedCut.frameCount(OUTPUT_RATE))[0]);
    sameChannel(render(secondCut, OUTPUT_RATE, secondCut.frameCount(OUTPUT_RATE))[0],
                editedFull[0].subarray(5, editedN - 5));

    var editedExport = edited.exportPCM(OUTPUT_RATE, 5, editedN - 5);
    sameChannel(editedExport.buffer[0], editedFull[0].subarray(5, editedN - 5));

    // A cut starting inside the reversed transition must not snap back to
    // the fragment's forward source position.
    var revBoundary = edited.fragments[0].frameCount(OUTPUT_RATE);
    var revWindow = edited.sliceFrames(OUTPUT_RATE, revBoundary, revBoundary + 4);
    assert.ok(revWindow.fragments.some(function(f) { return f.reverse; }));
    var revRendered = render(revWindow, OUTPUT_RATE, revWindow.frameCount(OUTPUT_RATE));
    sameChannel(revRendered[0], editedFull[0].subarray(revBoundary, revBoundary + 4));
    assert.notEqual(revRendered[0][0], take1[16] * 0.5);

    // ------------------------------------------------------------------
    // 13. Stream edges on a cut: over-fetch yields silence + isEnded,
    //     looped playback repeats the identical window, reset restarts it.
    // ------------------------------------------------------------------
    var edgeCut = tape.sliceFrames(OUTPUT_RATE, 3, 20);
    var edgeLen = edgeCut.frameCount(OUTPUT_RATE);
    var edgeRef = render(edgeCut, OUTPUT_RATE, edgeLen);

    var overStream = new TapeStream(edgeCut, OUTPUT_RATE);
    var over = overStream.fetch(edgeLen + 5);
    assert.equal(over[0].length, edgeLen + 5);
    assert.ok(overStream.isEnded);
    for (var oi = edgeLen; oi < over[0].length; oi++) {
        assert.equal(over[0][oi], 0);
        assert.equal(over[1][oi], 0);
    }
    sameChannel(over[0].subarray(0, edgeLen), edgeRef[0]);

    var loopStream = new TapeStream(edgeCut, OUTPUT_RATE);
    loopStream.isLooped = true;
    var twoPeriods = loopStream.fetch(edgeLen * 2);
    for (var li = 0; li < edgeLen; li++) {
        assert.equal(twoPeriods[0][li], twoPeriods[0][li + edgeLen]);
        assert.equal(twoPeriods[1][li], twoPeriods[1][li + edgeLen]);
    }
    loopStream.reset();
    loopStream.isLooped = true;
    var restarted = loopStream.fetch(edgeLen);
    sameChannel(restarted[0], edgeRef[0]);
    sameChannel(restarted[1], edgeRef[1]);

    // ------------------------------------------------------------------
    // 14. Deterministic fuzz: random tapes (mixed source rates, reverse,
    //     pitch shifts, pans) with random windows and nested re-cuts.
    // ------------------------------------------------------------------
    var fuzzRandom = 123456789;
    function rnd() {
        fuzzRandom = (fuzzRandom * 1103515245 + 12345) & 0x7fffffff;
        return fuzzRandom / 0x7fffffff;
    }
    var sourceRates = [ 8000, 22050, 32000, 44100, 48000 ];
    var pitches = [ 75, 100, 125, 150, 200, 300 ];
    var fuzzBuffers = [ dataA, dataB ];

    for (var trial = 0; trial < 60; trial++) {
        var fuzzTape = new Tape();
        var fragCount = 2 + ((rnd() * 4) | 0);
        for (var fi = 0; fi < fragCount; fi++) {
            var src = fuzzBuffers[(rnd() * fuzzBuffers.length) | 0];
            var srcRate = sourceRates[(rnd() * sourceRates.length) | 0];
            var srcStart = ((rnd() * (src.length - 8)) | 0) / srcRate;
            var srcDur = (4 + ((rnd() * 12) | 0)) / srcRate;
            fuzzTape.add_fragment(fragment(
                src, srcRate, srcStart, srcDur,
                rnd() < 0.5,
                pitches[(rnd() * pitches.length) | 0],
                [ 0, 25, 50, 75, 100 ][(rnd() * 5) | 0]
            ));
        }

        var fuzzRate = sourceRates[(rnd() * sourceRates.length) | 0];
        var fuzzTotal = fuzzTape.frameCount(fuzzRate);
        if (fuzzTotal === 0) {
            continue;
        }
        var fuzzFull = render(fuzzTape, fuzzRate, fuzzTotal);

        for (var wi = 0; wi < 8; wi++) {
            var fs = (rnd() * (fuzzTotal + 1)) | 0;
            var fe = fs + ((rnd() * (fuzzTotal - fs + 1)) | 0);
            if (fe < fs) {
                fe = fs;
            }
            var fuzzCut = fuzzTape.sliceFrames(fuzzRate, fs, fe);
            assert.equal(fuzzCut.frameCount(fuzzRate), fe - fs);
            var fuzzGot = render(fuzzCut, fuzzRate, fe - fs);
            sameChannel(fuzzGot[0], fuzzFull[0].subarray(fs, fe));
            sameChannel(fuzzGot[1], fuzzFull[1].subarray(fs, fe));

            if (fe - fs > 2) {
                var inner = fuzzCut.sliceFrames(fuzzRate, 1, fe - fs - 1);
                var innerOnce = fuzzTape.sliceFrames(fuzzRate, fs + 1, fe - 1);
                sameChannel(
                    render(inner, fuzzRate, inner.frameCount(fuzzRate))[0],
                    render(innerOnce, fuzzRate, innerOnce.frameCount(fuzzRate))[0]
                );
            }
        }
    }

    if (supportTapeNode) {
        var node = T("tape", { tape: tape });
        var nodeBuffer = node.getBuffer();
        assert.equal(nodeBuffer.samplerate, tape.fragments[0].samplerate);
        sameChannel(nodeBuffer.buffer[0],
            tape.exportPCM(tape.fragments[0].samplerate).buffer[0]);
    }
}

var failures = 0;
entries.forEach(function(entry) {
    var label = entry[0], T = entry[1];
    global.timbre = T;
    try {
        runSuite(label, T, label.indexOf("src") === 0);
        console.log("ok - " + label);
    } catch (err) {
        failures++;
        console.error("FAIL - " + label);
        console.error(err && err.stack || err);
    }
});

if (failures > 0) {
    process.exitCode = 1;
} else {
    console.log("SCISSOR_OK");
}
