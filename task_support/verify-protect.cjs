'use strict';

/*
 * Verification for the Mp3Encoder optional protection-range table.
 *
 * Run:   node task_support/verify-protect.cjs
 *
 * It checks, with real MP3 frame headers and a real decoder:
 *   1. default (no table) Mp3Encoder output still matches the captured
 *      golden hashes / the shipped baseline smoke test;
 *   2. the test signal contains both strongly correlated stereo material and
 *      one-sided "dot" impulses (left-only / right-only) at known absolute
 *      input-PCM frame positions, plus leading silence and an odd tail;
 *   3. every emitted frame is parsed from its real header: sync, MPEG-1 /
 *      Layer III, bitrate/samplerate, padding, the 2-bit mode field and the
 *      2-bit mode-extension field, and the frame walk tiles the stream using
 *      the physical frame length;
 *   4. header modes agree with the delay-corrected protection attribution:
 *      guarded frames are mode=00 (Stereo) + ext=0 (plain L/R), free frames
 *      are mode=01 (Joint Stereo) and the existing M/S analysis really picks
 *      ext=10 (MS) on correlated material (at least two modes enabled);
 *   5. the known one-sided markers land in guarded frames and, after decoding
 *      the actual bitstream with ffmpeg, their energy appears on the correct
 *      channel at the expected timeline position (L/R data belongs to the
 *      right side);
 *   6. encoding the identical input with several chunkings (uniform 1152,
 *      sizes near 576/1152 but never equal, prime-sized chunks, and one
 *      single encodeBuffer() of the whole signal) yields byte-identical MP3
 *      and identical per-frame decisions.
 */

const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const crypto = require('node:crypto');
const { spawnSync } = require('node:child_process');

const { Mp3Encoder } = require(path.join(__dirname, '..', 'src', 'js', 'index.js'));
const ProtectRanges = require(path.join(__dirname, '..', 'src', 'js', 'ProtectRanges.js'));

const SR = 44100;
const PRE_ROLL = ProtectRanges.PRE_ROLL; // 528 = ENCDELAY - MDCTDELAY
const FRAME_SIZE = 1152;                // MPEG-1, 2 granules * 576
const BITRATE_KBPS = 128;

// ---------------------------------------------------------------------------
// Test signal: correlated stereo bed + independent protected feeds + dots
// ---------------------------------------------------------------------------

const N = 144645; // ~3.28 s, deliberately not a multiple of 576 or 1152

// Editor-supplied protection intervals in absolute input-PCM frame numbers,
// half-open [start, end). P1 covers the host/interpreter segment with dots;
// P2 is a second, separate interval.
const TABLE = [
    [60000, 96000],
    [100000, 103000],
];

// One-sided dot markers: { p: absolute source frame, side: 'L'|'R' }
const MARKERS = [
    { p: 64000, side: 'L' },
    { p: 66000, side: 'R' },
    { p: 70000, side: 'L' },
    { p: 72000, side: 'R' },
    { p: 76000, side: 'L' },
    { p: 78000, side: 'R' },
    { p: 82000, side: 'L' },
    { p: 84000, side: 'R' },
    { p: 101500, side: 'R' },
    { p: 102200, side: 'L' },
];

function correlatedBed(i) {
    const t = i / SR;
    return Math.round(9000 * Math.sin(2 * Math.PI * 392 * t)
        + 5000 * Math.sin(2 * Math.PI * 587.33 * t)
        + 2500 * Math.sin(2 * Math.PI * 784 * t));
}

function protectedLeftBed(i) {
    const t = i / SR;
    return Math.round(6000 * Math.sin(2 * Math.PI * 220 * t)
        + 2500 * Math.sin(2 * Math.PI * 440 * t));
}

function protectedRightBed(i) {
    const t = i / SR;
    return Math.round(6000 * Math.sin(2 * Math.PI * 330 * t)
        + 2500 * Math.sin(2 * Math.PI * 660 * t));
}

function makeSignal() {
    const L = new Int16Array(N);
    const R = new Int16Array(N);

    for (let i = 0; i < N; i++) {
        let l = 0;
        let r = 0;
        if (i >= 2048 && i < 60000) {
            // Clearly correlated stereo material (identical L/R).
            l = r = correlatedBed(i);
        } else if (i >= 60000 && i < 96000) {
            // Protected host / interpretation segment: independent beds.
            l = protectedLeftBed(i);
            r = protectedRightBed(i);
        } else if (i >= 96000 && i < 100000) {
            l = r = correlatedBed(i);
        } else if (i >= 100000 && i < 103000) {
            l = protectedLeftBed(i);
            r = protectedRightBed(i);
        } else if (i >= 103000 && i < N - 8192) {
            l = r = correlatedBed(i);
        }
        // [0,2048) leading silence and [N-8192,N) trailing silence stay zero.
        L[i] = l;
        R[i] = r;
    }

    // One-sided dots (near full scale) at the marked absolute positions.
    for (const m of MARKERS) {
        if (m.side === 'L') {
            L[m.p] = 32000;
        } else {
            R[m.p] = 32000;
        }
    }
    return { L, R };
}

// Deterministic chunk sequences; none of the "weird" ones is 576 or 1152.
function chunksFromSequence(seq, total) {
    const chunks = [];
    let pos = 0;
    let i = 0;
    while (pos < total) {
        const size = Math.min(seq[i % seq.length], total - pos);
        chunks.push(size);
        pos += size;
        i++;
    }
    return chunks;
}

const CHUNKINGS = {
    uniform1152: (() => {
        const c = [];
        for (let p = 0; p < N; p += FRAME_SIZE) c.push(Math.min(FRAME_SIZE, N - p));
        return c;
    })(),
    nearGranuleSizes: chunksFromSequence([500, 501, 577, 575, 1151, 1153, 2000, 999, 1234, 777], N),
    primeSizes: chunksFromSequence([1, 2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47], N),
    classicWeird: chunksFromSequence([37, 1000, 577, 1153, 999, 2000, 13, 700, 1151, 576, 575, 1152, 4096, 777], N),
    oneCall: [N],
};

function encodeWith(signal, tableArg, chunks, extraOptions) {
    const encoder = new Mp3Encoder(2, SR, BITRATE_KBPS, tableArg, extraOptions);
    const parts = [];
    let pos = 0;
    for (const size of chunks) {
        const out = encoder.encodeBuffer(
            signal.L.subarray(pos, pos + size),
            signal.R.subarray(pos, pos + size));
        if (out.length > 0) parts.push(Buffer.from(out));
        pos += size;
    }
    const tail = encoder.flush();
    if (tail.length > 0) parts.push(Buffer.from(tail));
    return {
        stream: Buffer.concat(parts),
        decisions: encoder.getProtectionDecisions(),
        encoder,
    };
}

function sha256(buf) {
    return crypto.createHash('sha256').update(buf).digest('hex');
}

// Independent re-implementation of the attribution predicate used only by
// this test, so a shared mistake in ProtectRanges cannot self-confirm.
function inlineFrameProtected(k) {
    const base = -PRE_ROLL + FRAME_SIZE * k;
    const spans = [[base, base + 576], [base + 576, base + FRAME_SIZE]];
    return TABLE.some(([rs, re]) => spans.some(([s, e]) => s < re && rs < e));
}

// ---------------------------------------------------------------------------
// Real MP3 frame header parser / physical boundary walker
// ---------------------------------------------------------------------------

const MPEG1_BITRATES = [0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0];
const MPEG1_SAMPLERATES = [44100, 48000, 32000, 0];

function parseFrames(buf) {
    const frames = [];
    let off = 0;
    while (off < buf.length) {
        assert.ok(off + 4 <= buf.length, `truncated frame header at offset ${off}`);
        const b0 = buf[off];
        const b1 = buf[off + 1];
        const b2 = buf[off + 2];
        const b3 = buf[off + 3];

        assert.equal(b0, 0xff, `frame ${frames.length}: missing 0xFF sync at ${off}`);
        assert.equal(b1 & 0xe0, 0xe0, `frame ${frames.length}: bad sync bits at ${off}`);
        const versionId = (b1 >> 3) & 0x3; // 3 = MPEG-1
        const layerId = (b1 >> 1) & 0x3;   // 1 = Layer III
        const protectionBit = b1 & 0x1;    // 1 = no CRC
        const bitrateIndex = (b2 >> 4) & 0xf;
        const samplerateIndex = (b2 >> 2) & 0x3;
        const padding = (b2 >> 1) & 0x1;
        const mode = (b3 >> 6) & 0x3;       // 0=Stereo 1=Joint 2=Dual 3=Mono
        const modeExt = (b3 >> 4) & 0x3;    // joint-stereo extension

        assert.equal(versionId, 3, `frame ${frames.length}: expected MPEG-1`);
        assert.equal(layerId, 1, `frame ${frames.length}: expected Layer III`);
        assert.equal(protectionBit, 1, `frame ${frames.length}: expected no CRC`);
        assert.equal(bitrateIndex, 9, `frame ${frames.length}: expected 128 kbps index 9`);
        assert.equal(samplerateIndex, 0, `frame ${frames.length}: expected 44100 Hz index 0`);

        const bitrate = MPEG1_BITRATES[bitrateIndex] * 1000;
        const sampleRate = MPEG1_SAMPLERATES[samplerateIndex];
        const length = Math.floor((144 * bitrate) / sampleRate) + padding;

        frames.push({ index: frames.length, offset: off, length, padding, mode, modeExt });
        off += length;
    }
    assert.equal(off, buf.length,
        `frame walk ended at ${off} but stream is ${buf.length} bytes (physical boundary mismatch)`);
    return frames;
}

// ---------------------------------------------------------------------------
// Optional end-to-end side check via ffmpeg (real decoder of the bitstream)
// ---------------------------------------------------------------------------

function decodeS16Le(mp3Buf, label) {
    const tmpRoot = process.env.TMPDIR || os.tmpdir();
    const tmpDir = fs.mkdtempSync(path.join(tmpRoot, 'lame-protect-'));
    const mp3Path = path.join(tmpDir, 'in.mp3');
    const pcmPath = path.join(tmpDir, 'out.pcm');
    try {
        fs.writeFileSync(mp3Path, mp3Buf);
        const res = spawnSync('ffmpeg', [
            '-y', '-hide_banner', '-loglevel', 'error',
            '-i', mp3Path,
            '-ac', '2', '-ar', String(SR), '-f', 's16le', pcmPath,
        ], { encoding: 'utf8' });
        if (res.error && res.error.code === 'ENOENT') {
            throw new Error('ffmpeg is required for the decoded L/R side check but was not found on PATH');
        }
        assert.equal(res.status, 0, `ffmpeg decode failed for ${label}:\n${res.stderr}`);
        return fs.readFileSync(pcmPath);
    } finally {
        fs.rmSync(tmpDir, { recursive: true, force: true });
    }
}

function checkDecodedSides(stream) {
    const pcm = decodeS16Le(stream, 'protected verification stream');
    assert.ok(pcm.length >= 4 * N * 0.9, `decoded PCM too short: ${pcm.length} bytes`);
    const view = new DataView(pcm.buffer, pcm.byteOffset, pcm.byteLength);
    const decodedFrames = pcm.length / 4;

    const sample = (frame, channel) => view.getInt16((frame * 2 + channel) * 2, true);

    // Calibrate the fixed encode+decode pipeline delay from every marker:
    // the correct channel's dot peak should land at source p + D with the
    // same D for all markers (the encoder/decoder delay is stream-global).
    const alignments = MARKERS.map((m) => {
        const correctCh = m.side === 'L' ? 0 : 1;
        const wrongCh = 1 - correctCh;
        let best = { D: null, peak: 0 };
        for (let D = 700; D <= 1800; D++) {
            const q = m.p + D;
            let peak = 0;
            for (let k = q - 24; k <= q + 24; k++) {
                if (k >= 0 && k < decodedFrames) peak = Math.max(peak, Math.abs(sample(k, correctCh)));
            }
            if (peak > best.peak) best = { D, peak };
        }
        return { m, correctCh, wrongCh, D: best.D };
    });

    const sortedD = alignments.map((a) => a.D).sort((a, b) => a - b);
    const delayOffset = sortedD[Math.floor(sortedD.length / 2)];
    for (const a of alignments) {
        assert.ok(Math.abs(a.D - delayOffset) <= 4,
            `marker ${a.m.side}@${a.m.p}: alignment delay ${a.D} differs from global ${delayOffset}`);
    }

    const findings = [];
    for (const a of alignments) {
        const q = a.m.p + delayOffset;
        let correctPeak = 0;
        let wrongPeak = 0;
        for (let k = q - 32; k <= q + 32; k++) {
            if (k < 0 || k >= decodedFrames) continue;
            correctPeak = Math.max(correctPeak, Math.abs(sample(k, a.correctCh)));
            wrongPeak = Math.max(wrongPeak, Math.abs(sample(k, a.wrongCh)));
        }
        // The dot is a near-full-scale one-sample impulse: after lossy coding
        // its decoded transient is still the dominant event on its channel.
        assert.ok(correctPeak > 12000,
            `marker ${a.m.side}@${a.m.p}: correct-side decoded peak too weak (${correctPeak})`);
        // The opposite channel carries only its continuous independent bed
        // (~7k here); a dot on that side would produce a >11k transient.
        assert.ok(wrongPeak < 11000,
            `marker ${a.m.side}@${a.m.p}: opposite channel shows a dot-level peak (${wrongPeak})`);
        assert.ok(correctPeak > 1.8 * wrongPeak,
            `marker ${a.m.side}@${a.m.p}: correct/opposite ratio ${correctPeak}/${wrongPeak} too small`);
        findings.push({ marker: `${a.m.side}@${a.m.p}`, decodedAt: q, delay: delayOffset, correctPeak, wrongPeak });
        console.log(`    marker ${a.m.side}@${a.m.p}: decoded @${q} (delay ${delayOffset}), `
            + `correct=${correctPeak} opposite=${wrongPeak} ratio=${(correctPeak / Math.max(1, wrongPeak)).toFixed(2)}`);
    }
    return { decodedFrames, delayOffset, findings };
}

// ---------------------------------------------------------------------------
// Main
// ---------------------------------------------------------------------------

function main() {
    const signal = makeSignal();

    // --- 0. Shipped baseline still passes -----------------------------------
    const baseline = spawnSync(process.execPath, [path.join(__dirname, 'baseline.cjs')], { encoding: 'utf8' });
    assert.equal(baseline.status, 0, `task_support/baseline.cjs failed:\n${baseline.stdout}\n${baseline.stderr}`);
    console.log('ok  baseline.cjs:', baseline.stdout.trim());

    // --- 1. Default (no table) output unchanged vs captured golden ----------
    const goldenPath = path.join(__dirname, 'golden', 'golden.json');
    if (fs.existsSync(goldenPath)) {
        const golden = JSON.parse(fs.readFileSync(goldenPath, 'utf8'));

        // mono baseline fixture
        {
            const samples = new Int16Array(2304);
            for (let i = 0; i < samples.length; ++i) samples[i] = Math.round(10000 * Math.sin(i / 14));
            const enc = new Mp3Encoder(1, 44100, 128);
            const stream = Buffer.concat([
                Buffer.from(enc.encodeBuffer(samples.subarray(0, 987))),
                Buffer.from(enc.encodeBuffer(samples.subarray(987))),
                Buffer.from(enc.flush()),
            ]);
            assert.equal(sha256(stream), golden['mono-baseline'].sha256, 'default mono baseline output changed');
            console.log('ok  golden default mono baseline byte-identical');
        }
        // stereo signal fixture with the classic weird chunking
        {
            const { L, R } = makeGoldenStereo();
            const seq = [37, 1000, 577, 1153, 999, 2000, 13, 700, 1151, 576, 575, 1152, 4096, 777];
            const chunks = chunksFromSequence(seq, L.length);
            const enc = new Mp3Encoder(2, 44100, 128);
            const parts = [];
            let pos = 0;
            for (const size of chunks) {
                const out = enc.encodeBuffer(L.subarray(pos, pos + size), R.subarray(pos, pos + size));
                if (out.length) parts.push(Buffer.from(out));
                pos += size;
            }
            const tail = enc.flush();
            if (tail.length) parts.push(Buffer.from(tail));
            const stream = Buffer.concat(parts);
            assert.equal(sha256(stream), golden['stereo-signal'].sha256, 'default stereo output changed');
            console.log('ok  golden default stereo output byte-identical');
        }
    } else {
        console.log('skip golden regression (task_support/golden/golden.json absent)');
    }

    // --- 2. API parsing forms ------------------------------------------------
    assert.equal(ProtectRanges.parseProtectionSpec(null), null);
    assert.equal(ProtectRanges.parseProtectionSpec([]), null);
    const t1 = ProtectRanges.parseProtectionSpec(TABLE);
    assert.deepEqual(t1.ranges, TABLE);
    const t2 = ProtectRanges.parseProtectionSpec({ protectRanges: TABLE });
    assert.deepEqual(t2.ranges, TABLE);
    const t3 = ProtectRanges.parseProtectionSpec([60000, 96000]);
    assert.deepEqual(t3.ranges, [[60000, 96000]]);
    assert.throws(() => ProtectRanges.parseProtectionSpec([[100, 50]]), /end > start/);
    assert.throws(() => new Mp3Encoder(1, 44100, 128, { protectRanges: TABLE }), /stereo/);
    assert.throws(() => new Mp3Encoder(2, 22050, 64, { protectRanges: TABLE }), /MPEG-1/);

    // --- 2b. Start/end delay attribution edge cases -------------------------
    // Table covering the whole source [0, N): every frame (including frame 0,
    // whose first granule contains 528 leading zero samples plus source
    // frames [0,48), and the flush frames carrying end padding) is guarded.
    {
        const run = encodeWith(signal, { protectRanges: [[0, N]] }, CHUNKINGS.classicWeird);
        const fs2 = parseFrames(run.stream);
        assert.ok(fs2.every((f) => f.mode === 0 && f.modeExt === 0), 'whole-range table must force every frame to LR');
        assert.ok(run.decisions.every((d) => d.protected), 'whole-range decisions must all be protected');
        console.log(`ok  range [0,${N}) guards all ${fs2.length} frames (start delay + flush padding included)`);
    }
    // Table touching only the opening: frames 0..4 overlap [0,4096) under
    // the -528 granule shift; frame 0's granule 0 still reaches source 0.
    {
        const run = encodeWith(signal, { protectRanges: [[0, 4096]] }, CHUNKINGS.uniform1152);
        const fsOpen = parseFrames(run.stream);
        const guarded = run.decisions.map((d) => d.protected);
        const count = guarded.filter(Boolean).length;
        assert.deepEqual(fsOpen.map((f) => f.mode === 0), guarded);
        assert.ok(count >= 4 && count <= 6, `opening range guarded ${count} frames, expected ~5`);
        assert.equal(fsOpen[0].mode, 0, 'frame 0 must be guarded by a range starting at source 0');
        console.log(`ok  opening range [0,4096) guards ${count} frames; frame 0 (with 528-sample start pre-roll) is LR`);
    }
    // Tail table [N-3000, N): only the last few real/edge frames are guarded;
    // pure end-padding frames whose spans start at/after N stay free.
    {
        const run = encodeWith(signal, { protectRanges: [[N - 3000, N]] }, CHUNKINGS.classicWeird);
        const fsTail = parseFrames(run.stream);
        const headerGuarded = fsTail.map((f) => f.mode === 0);
        assert.deepEqual(headerGuarded, run.decisions.map((d) => d.protected));
        const guardedIdx = headerGuarded.map((g, i) => (g ? i : -1)).filter((i) => i >= 0);
        assert.ok(guardedIdx.length >= 1 && guardedIdx.length <= 6, `tail range guarded ${guardedIdx.length} frames`);
        assert.equal(guardedIdx[guardedIdx.length - 1], fsTail.length - 1,
            'range ending at N must guard the final frame that still touches real tail samples');
        console.log(`ok  tail range [${N - 3000},${N}) guards frames ${guardedIdx.join(',')}; end-padding handling consistent`);
    }

    // --- 3. Reference encode with the options-object table ------------------
    const reference = encodeWith(signal, { protectRanges: TABLE }, CHUNKINGS.classicWeird);
    const frames = parseFrames(reference.stream);
    const decisions = reference.decisions;
    assert.equal(decisions.length, frames.length, 'decision count must equal frame count');

    const modeCounts = {};
    const extCountsJoint = {};
    const protectedIndices = [];
    frames.forEach((f, i) => {
        const d = decisions[i];
        assert.equal(d.frameIndex, f.index, 'decision/frame order mismatch at ' + i);
        modeCounts[f.mode] = (modeCounts[f.mode] || 0) + 1;
        const expectedProtected = inlineFrameProtected(i);
        assert.equal(d.protected, expectedProtected, `attribution mismatch on frame ${i}`);
        assert.equal(f.mode === 0, expectedProtected, `header mode mismatch on frame ${i}`);
        if (expectedProtected) {
            protectedIndices.push(i);
            assert.equal(f.mode, 0, `protected frame ${i} must use header mode 00 (Stereo)`);
            assert.equal(f.modeExt, 0, `protected frame ${i} must use mode_ext 00 (LR)`);
            assert.ok(d.hits.length > 0, `protected frame ${i} must record overlapping granule hits`);
        } else {
            assert.equal(f.mode, 1, `free frame ${i} must keep joint-stereo header mode 01`);
            assert.ok(f.modeExt === 0 || f.modeExt === 2, `free frame ${i} has unexpected mode_ext ${f.modeExt}`);
            extCountsJoint[f.modeExt] = (extCountsJoint[f.modeExt] || 0) + 1;
        }
    });

    console.log(`ok  frames=${frames.length} bytes=${reference.stream.length} `
        + `headerModes=${JSON.stringify(modeCounts)} jointExt=${JSON.stringify(extCountsJoint)}`);
    console.log(`    protected frame indices (${protectedIndices.length}): `
        + `${protectedIndices[0]}..${protectedIndices[protectedIndices.length - 1]} `
        + `[${protectedIndices.join(',')}]`);

    // At least two encoding modes really enabled: plain Stereo/LR (mode 0)
    // and Joint Stereo (mode 1); and the original M/S analysis must have
    // selected MS extension (ext 2) on the correlated material.
    assert.ok(modeCounts[0] > 0, 'expected at least one mode=00 Stereo/LR frame');
    assert.ok(modeCounts[1] > 0, 'expected at least one mode=01 Joint-Stereo frame');
    assert.ok(extCountsJoint[2] > 0, 'expected the joint-stereo M/S analysis to enable MS (mode_ext=2)');
    console.log('ok  at least two header modes enabled (00 Stereo/LR and 01 Joint, with MS ext=10)');

    // Every one-sided marker must map to a protected frame via the delay
    // corrected granule grid: granule G spans [576G-528, 576G+48).
    for (const m of MARKERS) {
        const globalGranule = Math.floor((m.p + PRE_ROLL) / 576);
        const k = Math.floor(globalGranule / 2); // MPEG-1: two granules/frame
        assert.ok(k < frames.length, `marker ${m.side}@${m.p} maps past end of frames`);
        assert.equal(frames[k].mode, 0,
            `marker ${m.side}@${m.p} -> frame ${k} (granule ${globalGranule}) is not protected`);
    }
    console.log(`ok  all ${MARKERS.length} one-sided markers map into mode=00 protected frames`);

    // Physical boundaries: every frame's declared length walks exactly to EOF
    // (parseFrames already asserts this), and frame sizes are CBR 417/418.
    const sizes = new Set(frames.map((f) => f.length));
    assert.deepEqual([...sizes].sort((a, b) => a - b), [417, 418], 'unexpected physical frame sizes');
    console.log('ok  physical frame boundaries tile the stream (417/418 bytes, padding bit consistent)');

    // --- 4. Chunk-splitting invariance: decisions AND bytes ---------------
    const refHash = sha256(reference.stream);
    const refDecisionsJson = JSON.stringify(decisions);
    for (const [name, chunks] of Object.entries(CHUNKINGS)) {
        const run = encodeWith(signal, { protectRanges: TABLE }, chunks);
        const h = sha256(run.stream);
        assert.equal(h, refHash, `chunking "${name}" produced different MP3 bytes`);
        assert.equal(JSON.stringify(run.decisions), refDecisionsJson,
            `chunking "${name}" produced different frame decisions`);
        // Also parse the variant stream and re-walk headers as an extra check.
        const variantFrames = parseFrames(run.stream);
        assert.equal(variantFrames.length, frames.length, `chunking "${name}" frame count differs`);
        console.log(`ok  chunking "${name}" (${chunks.length} calls, sizes e.g. ${chunks.slice(0, 4).join('/')}) `
            + `-> identical bytes ${h.slice(0, 16)}… and identical decisions`);
    }

    // The bare table-array API form must behave identically to the options form.
    {
        const run = encodeWith(signal, TABLE, CHUNKINGS.classicWeird);
        assert.equal(sha256(run.stream), refHash, 'bare array table form differs from options form');
        console.log('ok  bare [[start,end],...] constructor argument equivalent to { protectRanges }');
    }

    // setProtectRanges() after construction (before the first encodeBuffer)
    // must yield the same bytes and decisions as the constructor option.
    {
        const encoder = new Mp3Encoder(2, SR, BITRATE_KBPS);
        encoder.setProtectRanges(TABLE);
        const parts = [];
        let pos = 0;
        for (const size of CHUNKINGS.classicWeird) {
            const out = encoder.encodeBuffer(signal.L.subarray(pos, pos + size), signal.R.subarray(pos, pos + size));
            if (out.length) parts.push(Buffer.from(out));
            pos += size;
        }
        const tail = encoder.flush();
        if (tail.length) parts.push(Buffer.from(tail));
        const stream = Buffer.concat(parts);
        assert.equal(sha256(stream), refHash, 'setProtectRanges path differs from constructor option');
        assert.deepEqual(encoder.getProtectionDecisions(), decisions);
        console.log('ok  encoder.setProtectRanges(table) before encoding matches constructor-option output');
    }

    // --- 5. Decoded bitstream: L/R data really belongs to the right side ---
    const side = checkDecodedSides(reference.stream);
    console.log(`ok  ffmpeg decoded ${side.decodedFrames} frames; global pipeline delay ${side.delayOffset} samples`);
    console.log('ok  every one-sided dot decodes on its own channel with no dot-level opposite-channel peak');

    console.log('\nVERIFY-PROTECT PASS: protection table attribution, header modes, '
        + 'side correctness and chunk invariance all verified.');
}

// Build the stereo golden fixture signal exactly like task_support/_golden_capture.cjs.
function makeGoldenStereo() {
    const N = 120000;
    const L = new Int16Array(N);
    const R = new Int16Array(N);
    for (let i = 0; i < N; i++) {
        const t = i / 44100;
        const bed = Math.round(8000 * Math.sin(2 * Math.PI * 440 * t) + 3000 * Math.sin(2 * Math.PI * 660 * t));
        L[i] = bed;
        R[i] = bed;
    }
    R[70000] = 30000;
    L[70000] = 0;
    L[72000] = -30000;
    R[72000] = 0;
    return { L, R };
}

main();
