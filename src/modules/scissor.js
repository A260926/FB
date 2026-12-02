(function(T) {
    "use strict";

    var DummyBuffer = new Float32Array(60);

    function Scissor(soundbuffer) {
        return new Tape(soundbuffer);
    }

    var silencebuffer = {
        buffer:DummyBuffer, samplerate:1
    };

    Scissor.silence = function(duration) {
        return new Scissor(silencebuffer).slice(0, 1).fill(duration);
    };

    Scissor.join = function(tapes) {
        var new_instance = new Tape();

        for (var i = 0; i < tapes.length; i++) {
            if (tapes[i] instanceof Tape) {
                new_instance.add_fragments(tapes[i].fragments);
            }
        }

        return new_instance;
    };

    function Tape(soundbuffer) {
        this.fragments = [];
        if (soundbuffer) {
            var samplerate = soundbuffer.samplerate || 44100;
            var duration   = soundbuffer.buffer[0].length / samplerate;
            this.fragments.push(
                new Fragment(soundbuffer, 0, duration)
            );
        }
    }
    Scissor.Tape = Tape;

    Tape.prototype.add_fragment = function(fragment) {
        this.fragments.push(fragment);
        return this;
    };

    Tape.prototype.add_fragments = function(fragments) {
        for (var i = 0; i < fragments.length; i++) {
            this.fragments.push(fragments[i]);
        }
        return this;
    };

    Tape.prototype.duration = function() {
        var result = 0;
        for (var i = 0; i < this.fragments.length; i++) {
            result += this.fragments[i].duration();
        }
        return result;
    };

    // Number of frames a TapeStream actually emits at `samplerate`. The
    // stream quantizes each fragment to whole frames: a forward fragment
    // emits ceil(W) frames and a reversed one floor(W), where W is the
    // fragment's (fractional) output length in frames.
    Tape.prototype.frameCount = function(samplerate) {
        var total = 0;
        for (var i = 0; i < this.fragments.length; i++) {
            total += this.fragments[i].frameCount(samplerate);
        }
        return total;
    };

    // Legacy seconds-based slicing. When `outputSamplerate` is a positive
    // number, `start` and `length` are instead interpreted as frame indices
    // at that samplerate (half-open window [start, start + length)).
    Tape.prototype.slice = function(start, length, outputSamplerate) {
        if (typeof outputSamplerate === "number" && isFinite(outputSamplerate) && outputSamplerate > 0) {
            return this.sliceFrames(outputSamplerate, Math.trunc(start), Math.trunc(start) + Math.trunc(length));
        }
        return this.sliceSeconds(start, length);
    };
    Tape.prototype.cut = Tape.prototype.slice;

    // Seconds-based cut, resolved on the frame grid of the first source
    // samplerate (the same rate getBuffer() historically rendered at).
    Tape.prototype.sliceSeconds = function(start, length) {
        var rate = 44100;
        if (this.fragments.length > 0) {
            rate = this.fragments[0].samplerate;
        }
        var startFrame = Math.round(start * rate);
        var lengthFrames = Math.round(length * rate);
        return this.sliceFrames(rate, startFrame, startFrame + lengthFrames);
    };

    // Frame-accurate cut on a timeline of `samplerate`: half-open interval
    // [startFrame, endFrame). Only fragment metadata is produced; no PCM of
    // the source tape is rendered or copied into a new array. The clipped
    // fragments carry explicit source read-head phases, so a fresh
    // TapeStream renders sample-for-sample the same frames the original
    // tape's stream emits at those timeline positions.
    Tape.prototype.sliceFrames = function(samplerate, startFrame, endFrame) {
        if (!(typeof samplerate === "number" && isFinite(samplerate) && samplerate > 0)) {
            throw new Error("invalid samplerate");
        }

        startFrame = Math.trunc(startFrame);
        endFrame   = Math.trunc(endFrame);
        if (startFrame < 0) {
            startFrame = 0;
        }

        var totalFrames = this.frameCount(samplerate);
        if (endFrame > totalFrames) {
            endFrame = totalFrames;
        }

        var new_instance = new Tape();
        if (endFrame <= startFrame) {
            return new_instance;
        }

        var entryFrame = 0;
        for (var i = 0; i < this.fragments.length; i++) {
            var fragment = this.fragments[i];
            var count = fragment.frameCount(samplerate);
            var lastFrame = entryFrame + count - 1;

            var a = Math.max(startFrame, entryFrame);
            var b = Math.min(endFrame - 1, lastFrame);
            if (a <= b) {
                new_instance.add_fragment(
                    fragment.clip(samplerate, entryFrame, a, b)
                );
            }

            entryFrame += count;
            if (entryFrame >= endFrame) {
                break;
            }
        }

        return new_instance;
    };

    Tape.prototype.concat = function(other) {
        var new_instance = new Tape();
        new_instance.add_fragments(this.fragments);
        new_instance.add_fragments(other.fragments);
        return new_instance;
    };

    Tape.prototype.loop = function(count) {
        var i;
        var orig_fragments = [];
        for (i = 0; i < this.fragments.length; i++) {
            orig_fragments.push(this.fragments[i].clone());
        }
        var new_instance = new Tape();
        for (i = 0; i < count; i++ ) {
            new_instance.add_fragments(orig_fragments);
        }
        return new_instance;
    };

    Tape.prototype.times = Tape.prototype.loop;

    Tape.prototype.split = function(count) {
        var splitted_duration = this.duration() / count;
        var results = [];
        for (var i = 0; i < count; i++) {
            results.push(this.slice(i * splitted_duration, splitted_duration));
        }
        return results;
    };

    Tape.prototype.fill = function(filled_duration) {
        var duration = this.duration();
        if (duration === 0) {
            throw "EmptyFragment";
        }
        var loop_count = (filled_duration / duration)|0;
        var remain = filled_duration % duration;

        return this.loop(loop_count).plus(this.slice(0, remain));
    };

    Tape.prototype.replace = function(start, length, replaced) {
        var new_instance = new Tape();
        var offset = start + length;

        new_instance = new_instance.plus(this.slice(0, start));

        var new_instance_duration = new_instance.duration();
        if (new_instance_duration < start) {
            new_instance = new_instance.plus(Scissor.silence(start-new_instance_duration));
        }

        new_instance = new_instance.plus(replaced);

        var duration = this.duration();
        if (duration > offset) {
            new_instance = new_instance.plus(this.slice(offset, duration - offset));
        }

        return new_instance;
    };

    Tape.prototype.reverse = function() {
        var new_instance = new Tape();

        for (var i = this.fragments.length; i--; ) {
            var fragment = this.fragments[i].clone();
            fragment.reverse = !fragment.isReversed();
            // The stored read-head phase is direction-specific; drop the
            // explicit geometry so the stream derives the new head from
            // the source range instead.
            fragment.beginIndex  = undefined;
            fragment.endIndex    = undefined;
            fragment.headIndex   = undefined;
            fragment.frameLength = undefined;
            fragment.frameRate   = undefined;
            fragment.countCache  = undefined;
            new_instance.add_fragment(fragment);
        }

        return new_instance;
    };

    Tape.prototype.pitch = function(pitch, stretch) {
        var new_instance = new Tape();

        stretch = stretch || false;
        for (var i = 0; i < this.fragments.length; i++) {
            var fragment = this.fragments[i].clone();
            fragment.pitch  *= pitch * 0.01;
            fragment.stretch = stretch;
            // A new pitch changes the head step and frame count, so any
            // explicit cut geometry must be re-derived by the stream.
            fragment.beginIndex  = undefined;
            fragment.endIndex    = undefined;
            fragment.headIndex   = undefined;
            fragment.frameLength = undefined;
            fragment.frameRate   = undefined;
            fragment.countCache  = undefined;
            new_instance.add_fragment(fragment);
        }

        return new_instance;
    };

    Tape.prototype.stretch = function(factor) {
        var factor_for_pitch = 1 / (factor * 0.01) * 100;
        return this.pitch(factor_for_pitch, true);
    };

    Tape.prototype.pan = function(right_percent) {
        var new_instance = new Tape();
        if (right_percent > 100) {
            right_percent = 100;
        } else if (right_percent < 0) {
            right_percent = 0;
        }
        for (var i = 0; i < this.fragments.length; i++) {
            var fragment = this.fragments[i].clone();
            fragment.pan = right_percent;
            new_instance.add_fragment(fragment);
        }

        return new_instance;
    };

    Tape.prototype.silence = function() {
        return Scissor.silence(this.duration());
    };

    Tape.prototype.join = function(tapes) {
        var new_instance = new Tape();

        for (var i = 0; i < tapes.length; i++) {
            if (tapes[i] instanceof Tape) {
                new_instance.add_fragments(tapes[i].fragments);
            }
        }

        return new_instance;
    };

    // Offline export: render the half-open frame window [startFrame,
    // endFrame) at `samplerate` through a TapeStream, the same engine used
    // for real-time chunked fetch(). Only the requested window is rendered.
    // Pan and the floating-point SignalArray format are kept untouched.
    Tape.prototype.exportPCM = function(samplerate, startFrame, endFrame) {
        samplerate = samplerate || 44100;

        var window_tape = this;
        if (startFrame !== undefined || endFrame !== undefined) {
            startFrame = startFrame === undefined ? 0 : Math.trunc(startFrame);
            endFrame   = endFrame   === undefined ? this.frameCount(samplerate) : Math.trunc(endFrame);
            window_tape = this.sliceFrames(samplerate, startFrame, endFrame);
        }

        var total_samples = window_tape.frameCount(samplerate);
        var stream = new TapeStream(window_tape, samplerate);
        return {
            samplerate: samplerate,
            buffer    : stream.fetch(total_samples)
        };
    };

    Tape.prototype.getBuffer = function(samplerate) {
        if (samplerate === undefined) {
            samplerate = 44100;
            if (this.fragments.length > 0) {
                samplerate = this.fragments[0].samplerate;
            }
        }
        return this.exportPCM(samplerate);
    };

    function Fragment(soundbuffer, start, duration, reverse, pitch, stretch, pan) {
        if (!soundbuffer) {
            soundbuffer = silencebuffer;
        }
        this.buffer     = soundbuffer.buffer[0];
        this.samplerate = soundbuffer.samplerate || 44100;
        this.start     = start;
        this._duration = duration;
        this.reverse = reverse || false;
        this.pitch   = pitch   || 100;
        this.stretch = stretch || false;
        this.pan     = pan     || 50;
        // Explicit source-sample geometry, written by frame-accurate cuts.
        // When undefined the stream derives begin/end/head from start and
        // _duration exactly as it always has.
        this.beginIndex = undefined;
        this.endIndex   = undefined;
        this.headIndex  = undefined;
        // Whole output frames this geometry emits, at frameRate. Cached so
        // no floating-point round-trip can move a fragment boundary.
        this.frameLength = undefined;
        this.frameRate   = undefined;
        // Memoized frame counts per samplerate. Fragments are never mutated
        // in place (edits produce clones), so a cached count stays valid for
        // the lifetime of the instance.
        this.countCache  = undefined;
    }

    Fragment.prototype.duration = function() {
        return this._duration * (100 / this.pitch);
    };
    Fragment.prototype.original_duration = function() {
        return this._duration;
    };
    Fragment.prototype.isReversed = function() {
        return this.reverse;
    };
    Fragment.prototype.isStretched = function() {
        return this.stretched;
    };

    // Signed source-sample step per output frame, identical to the value
    // TapeStream.fetch() computes (negative while reversed).
    Fragment.prototype.indexIncr = function(samplerate) {
        var incr = this.samplerate / (samplerate * 100) * this.pitch;
        return this.reverse ? -incr : incr;
    };

    // Explicit cut geometry is only valid for the samplerate it was
    // computed at; at any other rate the fragment behaves like a legacy
    // one and the stream derives everything from start/_duration.
    Fragment.prototype.hasGeometry = function(samplerate) {
        return this.frameLength !== undefined && this.frameRate === samplerate;
    };

    // Fragments produced by a frame cut own their exact frame length, so
    // the stream switches them by counting frames instead of waiting for
    // the fractional source range to exit (which rounding could move by a
    // frame, especially when re-rendered at another samplerate).
    Fragment.prototype.isClipped = function() {
        return this.beginIndex !== undefined;
    };

    Fragment.prototype.sourceBegin = function(samplerate) {
        if (this.beginIndex !== undefined && this.frameRate === samplerate) {
            return this.beginIndex;
        }
        return this.start * this.samplerate;
    };

    Fragment.prototype.sourceEnd = function(samplerate) {
        if (this.endIndex !== undefined && this.frameRate === samplerate) {
            return this.endIndex;
        }
        return this.sourceBegin(samplerate) + this.original_duration() * this.samplerate;
    };

    // Read head (fractional source index) this fragment presents on its
    // first output frame when it enters the stream.
    Fragment.prototype.headAtEntry = function(samplerate) {
        if (this.headIndex !== undefined && this.hasGeometry(samplerate)) {
            return this.headIndex;
        }
        var incr = this.indexIncr(samplerate);
        if (this.reverse) {
            return this.sourceEnd(samplerate) + incr;
        }
        return this.sourceBegin(samplerate);
    };

    // Whole output frames the stream emits for this fragment. The stream
    // is the ground truth: it switches fragments by the fractional read
    // head leaving [begin, end), and a whole-number frame count reached
    // through floating-point arithmetic (e.g. 1.9999999999999998) cannot be
    // recovered by ceil/floor of duration*rate. Replay the exact same head
    // walk with scalar arithmetic instead -- no PCM is materialized.
    Fragment.prototype.frameCount = function(samplerate) {
        if (this.hasGeometry(samplerate)) {
            return this.frameLength;
        }
        if (this.countCache && Object.prototype.hasOwnProperty.call(this.countCache, samplerate)) {
            return this.countCache[samplerate];
        }

        var count;
        var frames = this.duration() * samplerate;
        // Comfortably away from a whole frame count: rounding is exact.
        if (Math.abs(frames - Math.round(frames)) > 1e-6) {
            count = this.reverse ? Math.floor(frames) : Math.ceil(frames);
        } else {
            // On the boundary, floating-point error could flip the count;
            // replay the stream's exact scalar head walk to decide the
            // final frame.
            var begin = this.start * this.samplerate;
            var end   = begin + this.original_duration() * this.samplerate;
            var step  = this.samplerate / (samplerate * 100) * this.pitch;
            var head  = this.reverse ? end - step : begin;
            count = 0;
            if (this.reverse) {
                while (head >= begin) {
                    count++;
                    head -= step;
                }
            } else {
                while (head < end) {
                    count++;
                    head += step;
                }
            }
        }

        if (!this.countCache) {
            this.countCache = {};
        }
        this.countCache[samplerate] = count;
        return count;
    };

    // Build a clipped copy covering output frames [a, b] (inclusive), given
    // that this fragment enters the original stream at `entryFrame`. The
    // explicit geometry makes a fresh stream over the clip reproduce every
    // source read head of the original stream, at every frame and across
    // the real fragment boundary. Heads are advanced with the same repeated
    // addition TapeStream uses, so no floating-point reassociation can move
    // a read head by even one ULP.
    Fragment.prototype.clip = function(samplerate, entryFrame, a, b) {
        var new_fragment = this.clone();
        var incr = this.indexIncr(samplerate);
        var headA = this.headAtEntry(samplerate);
        var k, kmax;
        for (k = 0, kmax = a - entryFrame; k < kmax; k++) {
            headA += incr;
        }

        var outputFrames = b - a + 1;
        var headB = headA;
        for (k = 1; k < outputFrames; k++) {
            headB += incr;
        }

        if (this.reverse) {
            // Heads move downward: end sits one step above the first head,
            // begin is the last head (the frame after it falls below begin).
            new_fragment.endIndex   = headA - incr;
            new_fragment.beginIndex = headB;
        } else {
            // Heads move upward: begin is the first head, end sits one step
            // past the last head (the next frame exits the range).
            new_fragment.beginIndex = headA;
            new_fragment.endIndex   = headB + incr;
        }
        new_fragment.headIndex = headA;
        // Keep the time-based view consistent with the rendered frame count
        // so repeated cuts and duration() stay on the same frame grid.
        new_fragment.start = new_fragment.beginIndex / this.samplerate;
        new_fragment._duration = outputFrames * this.pitch / (100 * samplerate);
        new_fragment.frameLength = outputFrames;
        new_fragment.frameRate   = samplerate;
        // start/_duration changed: counts cached for any other rate are stale.
        new_fragment.countCache  = undefined;
        return new_fragment;
    };

    // Legacy seconds-based entry point kept for compatibility; frame-based
    // cutting goes through sliceFrames() above.
    Fragment.prototype.create = function(remaining_start, remaining_length) {
        var duration = this.duration();
        if (remaining_start >= duration) {
            return [null, remaining_start - duration, remaining_length];
        }

        var have_remain_to_retuen = (remaining_start + remaining_length) >= duration;

        var new_length;
        if (have_remain_to_retuen) {
            new_length = duration - remaining_start;
            remaining_length -= new_length;
        } else {
            new_length = remaining_length;
            remaining_length = 0;
        }

        var new_fragment = this.clone();
        var source_offset    = remaining_start * this.pitch * 0.01;
        var source_duration  = new_length * this.pitch * 0.01;
        if (this.reverse) {
            new_fragment.start = this.start + this._duration - (source_offset + source_duration);
            new_fragment.reverse = true;
        } else {
            new_fragment.start = this.start + source_offset;
            new_fragment.reverse = false;
        }
        new_fragment._duration = source_duration;
        new_fragment.beginIndex = undefined;
        new_fragment.endIndex   = undefined;
        new_fragment.headIndex  = undefined;
        new_fragment.frameLength = undefined;
        new_fragment.frameRate   = undefined;
        new_fragment.countCache  = undefined;
        return [new_fragment, 0, remaining_length];
    };

    Fragment.prototype.clone = function() {
        var new_instance = new Fragment();
        new_instance.buffer     = this.buffer;
        new_instance.samplerate = this.samplerate;
        new_instance.start     = this.start;
        new_instance._duration = this._duration;
        new_instance.reverse   = this.reverse;
        new_instance.pitch     = this.pitch;
        new_instance.stretch   = this.stretch;
        new_instance.pan       = this.pan;
        new_instance.beginIndex = this.beginIndex;
        new_instance.endIndex   = this.endIndex;
        new_instance.headIndex  = this.headIndex;
        new_instance.frameLength = this.frameLength;
        new_instance.frameRate   = this.frameRate;
        // Identical geometry, so previously counted lengths stay valid.
        new_instance.countCache  = this.countCache;
        return new_instance;
    };
    Scissor.Fragment = Fragment;


    function TapeStream(tape, samplerate) {
        this.tape = tape;
        this.fragments  = tape.fragments;
        this.samplerate = samplerate || 44100;

        this.isEnded = false;
        this.buffer  = null;
        this.bufferIndex = 0;
        this.bufferIndexIncr  = 0;
        this.bufferBeginIndex = 0;
        this.bufferEndIndex   = 0;
        this.fragment      = null;
        this.fragmentIndex = 0;
        // Frames left on a clipped fragment; Infinity means "leave the
        // fragment by the floating-point source range", as before.
        this.fragmentRemaining = Infinity;
        this.panL = 0.5;
        this.panR = 0.5;
    }
    Scissor.TapeStream = TapeStream;

    TapeStream.prototype.reset = function() {
        this.isEnded = false;
        this.buffer  = null;
        this.bufferIndex = 0;
        this.bufferIndexIncr  = 0;
        this.bufferBeginIndex = 0;
        this.bufferEndIndex   = 0;
        this.fragment      = null;
        this.fragmentIndex = 0;
        this.fragmentRemaining = Infinity;
        this.panL = 0.5;
        this.panR = 0.5;
        this.isLooped = false;
        return this;
    };

    TapeStream.prototype.fetch = function(n) {
        var cellL = new T.fn.SignalArray(n);
        var cellR = new T.fn.SignalArray(n);
        var fragments     = this.fragments;

        if (fragments.length === 0) {
            return [cellL, cellR];
        }

        var samplerate  = this.samplerate * 100;
        var buffer      = this.buffer;
        var bufferIndex = this.bufferIndex;
        var bufferIndexIncr = this.bufferIndexIncr;
        var bufferBeginIndex = this.bufferBeginIndex;
        var bufferEndIndex   = this.bufferEndIndex;
        var fragment      = this.fragment;
        var fragmentIndex = this.fragmentIndex;
        var fragmentRemaining = this.fragmentRemaining;
        var pan;
        var panL = this.panL;
        var panR = this.panR;

        for (var i = 0; i < n; i++) {
            while (!buffer ||
                   (fragment && fragment.isClipped()
                     ? fragmentRemaining <= 0
                     : bufferIndex < bufferBeginIndex || bufferIndex >= bufferEndIndex)) {
                if (!fragment || fragmentIndex < fragments.length) {
                    fragment = fragments[fragmentIndex++];
                    buffer   = fragment.buffer;
                    bufferIndexIncr = fragment.samplerate / samplerate * fragment.pitch;
                    bufferBeginIndex = fragment.sourceBegin(this.samplerate);
                    bufferEndIndex   = fragment.sourceEnd(this.samplerate);

                    pan = (fragment.pan * 0.01);
                    panL = 1 - pan;
                    panR = pan;

                    if (fragment.isClipped()) {
                        // Clipped fragments switch on an exact frame count so
                        // rounding of the fractional source range can never
                        // steal or duplicate a boundary frame.
                        fragmentRemaining = fragment.frameCount(this.samplerate);
                    }

                    if (fragment.reverse) {
                        bufferIndexIncr *= -1;
                        bufferIndex = fragment.hasGeometry(this.samplerate)
                            ? fragment.headIndex
                            : bufferEndIndex + bufferIndexIncr;
                    } else {
                        bufferIndex = fragment.hasGeometry(this.samplerate)
                            ? fragment.headIndex
                            : bufferBeginIndex;
                    }
                } else {
                    if (this.isLooped) {
                        buffer  = null;
                        bufferIndex = 0;
                        bufferIndexIncr  = 0;
                        bufferBeginIndex = 0;
                        bufferEndIndex   = 0;
                        fragment      = null;
                        fragmentIndex = 0;
                        fragmentRemaining = Infinity;
                    } else {
                        this.isEnded = true;
                        buffer   = DummyBuffer;
                        bufferIndexIncr = 0;
                        bufferIndex = 0;
                        break;
                    }
                }
            }
            cellL[i] = buffer[bufferIndex|0] * panL;
            cellR[i] = buffer[bufferIndex|0] * panR;
            bufferIndex += bufferIndexIncr;
            if (fragment && fragment.isClipped()) {
                fragmentRemaining--;
            }
        }
        this.buffer      = buffer;
        this.bufferIndex = bufferIndex;
        this.bufferIndexIncr  = bufferIndexIncr;
        this.bufferBeginIndex = bufferBeginIndex;
        this.bufferEndIndex   = bufferEndIndex;
        this.fragment      = fragment;
        this.fragmentIndex = fragmentIndex;
        this.fragmentRemaining = fragmentRemaining;
        this.panL = panL;
        this.panR = panR;

        return [cellL, cellR];
    };

    T.modules.Scissor = Scissor;

})(timbre);
