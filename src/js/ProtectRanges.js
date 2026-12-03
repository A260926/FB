/**
 * Protection interval table for Mp3Encoder.
 *
 * The use case: a stereo export where the left channel is the main program and
 * the right channel is a simultaneous interpretation feed. The editor marks
 * the absolute input-PCM frame intervals that must keep plain independent
 * L/R coding (the segment is later split into two independent feeds), while
 * all other material keeps lamejs' existing joint-stereo (M/S) analysis.
 *
 * Coordinate system
 * -----------------
 * Ranges are half-open intervals [startFrame, endFrame) in the ABSOLUTE
 * frame numbering of the input PCM timeline: source frame 0 is the first
 * sample of the first Int16Array handed to encodeBuffer(left, right), and the
 * counter continues across every encodeBuffer() call. Application chunk
 * sizes (1152, 987, 37, ...) are deliberately not part of the mapping: the
 * encoder's internal rolling buffer is fed by the same sample stream no
 * matter how the caller chops it, so frame attribution and encoded bytes
 * are identical for any chunking.
 *
 * Encoder delay conversion
 * ------------------------
 * The encoder does not put source sample 0 at the start of the frame buffer.
 * In Lame.lame_init_old the rolling analysis buffer is pre-rolled with
 *
 *     gfc.mf_size = Encoder.ENCDELAY - Encoder.MDCTDELAY = 576 - 48 = 528
 *
 * zero samples (the encoder's inherent start delay; ENCDELAY is the LAME
 * encoder delay and MDCTDELAY is the Takehiro MDCT delay). Every emitted
 * MPEG-1 frame then encodes from mfbuf[0] and shifts the buffer by exactly
 * gfp.framesize = 2 * 576 = 1152 samples. Consequently frame k's nominal
 * 1152 PCM window starts at source-timeline coordinate
 *
 *     base(k) = -(ENCDELAY - MDCTDELAY) + framesize * k = -528 + 1152 * k
 *
 * and its two granules (576 samples each) cover
 *
 *     granule 0: [base(k), base(k) + 576)
 *     granule 1: [base(k) + 576, base(k) + 1152)
 *
 * Coordinates below 0 are the encoder's leading zero padding (frame 0
 * granule 0 only reaches source sample 0 at its last 48 samples). Coordinates
 * at/above the supplied source length are the flush-time end padding:
 * lame_encode_flush() feeds the POSTDELAY/framesize rounding zeros through
 * the same frame pipeline. The psychoacoustic FFT look-ahead windows (which
 * extend well past the 1152 frame samples) are NOT used for attribution:
 * they are analysis windows that read future samples, not the granule's own
 * PCM.
 *
 * A frame is protected whenever ANY of its granules overlaps ANY protected
 * interval. The whole frame is then encoded with the L/R masking thresholds
 * (masking_LR) and the plain L/R MDCT coefficients (mode_ext = MPG_MD_LR_LR),
 * and its frame header advertises mode = Stereo (00). Non-protected frames
 * go through the unchanged joint-stereo decision, including the rule that
 * M/S is only chosen when the L and R block types agree in both granules.
 *
 * Scope (this iteration): stereo (2 channels), MPEG-1 (32/44.1/48 kHz),
 * input and output sample rate equal (no resampling).
 */

var Encoder = require('./Encoder.js');

/**
 * Number of zero samples pre-rolled in front of the first frame buffer.
 * Exposed for tests and documentation.
 */
var PRE_ROLL = Encoder.ENCDELAY - Encoder.MDCTDELAY; // 528

/**
 * Normalize a protection table into a sorted, merged list of half-open
 * [start, end) integer intervals.
 *
 * Accepted element shapes:
 *   [startFrame, endFrame]            (array pair)
 *   { start: s, end: e }              (also accepts {begin, end})
 */
function normalizeRanges(spec) {
    if (spec == null) {
        return [];
    }
    if (!Array.isArray(spec)) {
        throw new TypeError('protectRanges must be an array of [start, end] intervals');
    }

    var ranges = [];
    for (var i = 0; i < spec.length; i++) {
        var item = spec[i];
        var start;
        var end;
        if (Array.isArray(item)) {
            start = item[0];
            end = item[1];
        } else if (item != null && typeof item === 'object') {
            start = item.start != null ? item.start : item.begin;
            end = item.end != null ? item.end : item.finish;
        } else {
            throw new TypeError('each protection range must be a [start, end] pair or {start, end}');
        }

        start = Number(start);
        end = Number(end);
        if (!isFinite(start) || !isFinite(end)) {
            throw new RangeError('protection range bounds must be finite numbers');
        }
        start = Math.floor(start);
        end = Math.floor(end);
        if (start < 0) {
            throw new RangeError('protection range start frame must be >= 0 (got ' + start + ')');
        }
        if (end <= start) {
            throw new RangeError('protection range must be [start, end) with end > start (got [' + start + ', ' + end + '])');
        }
        ranges.push([start, end]);
    }

    ranges.sort(function (a, b) {
        return a[0] - b[0] || a[1] - b[1];
    });

    // Merge overlapping (and adjacent) intervals so querying is a plain
    // sorted overlap test. Coverage semantics are unchanged.
    var merged = [];
    for (var j = 0; j < ranges.length; j++) {
        var cur = ranges[j];
        var last = merged[merged.length - 1];
        if (last != null && cur[0] <= last[1]) {
            if (cur[1] > last[1]) {
                last[1] = cur[1];
            }
        } else {
            merged.push([cur[0], cur[1]]);
        }
    }
    return merged;
}

/**
 * Return the absolute source-timeline spans of the granules of frame
 * frameIndex (0-based emission order, matching gfp.frameNum at encode time).
 *
 * @param {number} frameIndex 0-based MP3 frame number
 * @param {number} framesize  gfp.framesize (1152 for MPEG-1, 576 for MPEG-2)
 * @param {number} modeGr     gfc.mode_gr (2 for MPEG-1, 1 for MPEG-2)
 * @returns {Array<{granule:number, start:number, end:number}>}
 */
function granuleSpans(frameIndex, framesize, modeGr) {
    var granules = modeGr || (framesize / 576);
    var base = -PRE_ROLL + framesize * frameIndex;
    var spans = [];
    for (var gr = 0; gr < granules; gr++) {
        var start = base + gr * 576;
        spans.push({ granule: gr, start: start, end: start + 576 });
    }
    return spans;
}

/**
 * A resolved protection table. Attach as gfc.protectTable; the encoder calls
 * evaluate() once per emitted frame before the stereo-mode decision.
 */
function ProtectionTable(spec) {
    this.ranges = normalizeRanges(spec);
    this.PRE_ROLL = PRE_ROLL;
    /**
     * One compact decision record per frame, in emission order. Useful for
     * verification and for the editor UI to show which frames were guarded.
     */
    this.decisions = [];
}

ProtectionTable.prototype.hasRanges = function () {
    return this.ranges.length > 0;
};

/**
 * Decide whether frame frameIndex must be encoded as protected L/R.
 * Pure with respect to encoder state beyond frame number and format.
 */
ProtectionTable.prototype.evaluate = function (frameIndex, gfp) {
    var framesize = gfp.framesize;
    var modeGr = gfp.internal_flags ? gfp.internal_flags.mode_gr : null;
    var spans = granuleSpans(frameIndex, framesize, modeGr);
    var hits = [];

    for (var gi = 0; gi < spans.length; gi++) {
        var span = spans[gi];
        for (var ri = 0; ri < this.ranges.length; ri++) {
            var range = this.ranges[ri];
            var overlapStart = Math.max(span.start, range[0]);
            var overlapEnd = Math.min(span.end, range[1]);
            if (overlapStart < overlapEnd) {
                hits.push({
                    granule: span.granule,
                    rangeStart: range[0],
                    rangeEnd: range[1],
                    spanStart: span.start,
                    spanEnd: span.end,
                    overlapStart: overlapStart,
                    overlapEnd: overlapEnd
                });
            }
        }
    }

    var decision = {
        frameIndex: frameIndex,
        spans: spans.map(function (s) {
            return { granule: s.granule, start: s.start, end: s.end };
        }),
        protected: hits.length > 0,
        hits: hits
    };
    this.decisions.push(decision);
    return decision;
};

/**
 * Parse the optional fourth Mp3Encoder constructor argument.
 *
 * Accepted forms:
 *   new Mp3Encoder(2, 44100, 128, [[60000, 96000], [100000, 103000]])
 *   new Mp3Encoder(2, 44100, 128, [60000, 96000])          // single range shorthand
 *   new Mp3Encoder(2, 44100, 128, { protectRanges: [[...]] })
 *
 * Returns null when no table was supplied (the encoder keeps its historical
 * default behavior and output byte-for-byte).
 */
function parseProtectionSpec(options) {
    if (options == null) {
        return null;
    }
    if (Array.isArray(options)) {
        if (options.length === 0) {
            return null;
        }
        // A bare [start, end] pair looks like an interval itself; a table is
        // an array of intervals whose first element is an array/object.
        if (typeof options[0] === 'number') {
            return new ProtectionTable([options]);
        }
        return new ProtectionTable(options);
    }
    if (typeof options === 'object') {
        var spec = options.protectRanges != null ? options.protectRanges
            : options.protectedRanges != null ? options.protectedRanges
            : options.protectionRanges != null ? options.protectionRanges
            : options.ranges != null ? options.ranges
            : options.protect != null ? options.protect
            : null;
        if (spec == null) {
            return null;
        }
        return new ProtectionTable(spec);
    }
    throw new TypeError('Mp3Encoder: the optional fourth argument must be a protection range table or an options object');
}

module.exports = {
    ProtectionTable: ProtectionTable,
    parseProtectionSpec: parseProtectionSpec,
    normalizeRanges: normalizeRanges,
    granuleSpans: granuleSpans,
    PRE_ROLL: PRE_ROLL
};
