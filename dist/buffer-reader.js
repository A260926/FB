"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.BufferReader = void 0;
class BufferReader {
    constructor(offset = 0) {
        // The logical byte stream the reader walks forward through. In the common
        // case this is a single Buffer (see setBuffer); when a message spans several
        // network segments it is the parser's pending segment queue. The reader
        // never mutates the bytes it reads.
        this.segments = [Buffer.allocUnsafe(0)];
        this.segmentIndex = 0;
        // Kept for backwards compatibility with code (and tests) that inspect
        // `reader.buffer` after setBuffer; it points at the buffer most recently
        // passed to setBuffer.
        this.buffer = Buffer.allocUnsafe(0);
        // TODO(bmc): support non-utf8 encoding?
        this.encoding = 'utf-8';
        this.offset = offset;
    }
    setBuffer(offset, buffer) {
        this.buffer = buffer;
        this.segments = [buffer];
        this.segmentIndex = 0;
        this.offset = offset;
    }
    // Read from an ordered list of segments starting at `startOffset` inside
    // `segments[startSegment]`. Used when a message is split across network reads.
    setSegments(segments, startSegment, startOffset) {
        this.segments = segments;
        this.segmentIndex = startSegment;
        this.offset = startOffset;
    }
    // Advance the read cursor by `bytes`, crossing segment boundaries.
    skip(bytes) {
        this.advance(bytes);
    }
    int16() {
        const segment = this.segments[this.segmentIndex];
        if (this.offset + 2 <= segment.length) {
            const result = segment.readInt16BE(this.offset);
            this.advanceCursor(2);
            return result;
        }
        // The value straddles a segment boundary - assemble it byte by byte and
        // sign-extend the 16-bit result (the `<< 8` only sets the sign bit for a
        // full 32-bit shift, so FFFF must become -1 rather than 65535).
        const value = (this.byte() << 8) | this.byte();
        return (value << 16) >> 16;
    }
    byte() {
        const segment = this.segments[this.segmentIndex];
        const result = segment[this.offset];
        this.advanceCursor(1);
        return result;
    }
    int32() {
        const segment = this.segments[this.segmentIndex];
        if (this.offset + 4 <= segment.length) {
            const result = segment.readInt32BE(this.offset);
            this.advanceCursor(4);
            return result;
        }
        const b0 = this.byte();
        const b1 = this.byte();
        const b2 = this.byte();
        const b3 = this.byte();
        return (b0 << 24) | (b1 << 16) | (b2 << 8) | b3;
    }
    uint32() {
        const segment = this.segments[this.segmentIndex];
        if (this.offset + 4 <= segment.length) {
            const result = segment.readUInt32BE(this.offset);
            this.advanceCursor(4);
            return result;
        }
        const b0 = this.byte();
        const b1 = this.byte();
        const b2 = this.byte();
        const b3 = this.byte();
        return ((b0 << 24) | (b1 << 16) | (b2 << 8) | b3) >>> 0;
    }
    string(length) {
        if (length === 0) {
            return '';
        }
        const segment = this.segments[this.segmentIndex];
        if (this.offset + length <= segment.length) {
            const result = segment.toString(this.encoding, this.offset, this.offset + length);
            this.advanceCursor(length);
            return result;
        }
        return this.readSpanningString(length);
    }
    cstring() {
        // Locate the NUL terminator across segment boundaries first, then decode
        // the content with `string` so split multi-byte UTF-8 sequences are handled.
        let scanSegment = this.segmentIndex;
        let scanOffset = this.offset;
        let nulSegment = scanSegment;
        let nulOffset = -1;
        while (true) {
            const segment = this.segments[scanSegment];
            while (scanOffset < segment.length) {
                if (segment[scanOffset] === 0) {
                    nulSegment = scanSegment;
                    nulOffset = scanOffset;
                    break;
                }
                scanOffset += 1;
            }
            if (nulOffset !== -1) {
                break;
            }
            scanSegment += 1;
            scanOffset = 0;
        }
        let contentLength;
        if (nulSegment === this.segmentIndex) {
            contentLength = nulOffset - this.offset;
        }
        else {
            contentLength = this.segments[this.segmentIndex].length - this.offset;
            for (let i = this.segmentIndex + 1; i < nulSegment; i++) {
                contentLength += this.segments[i].length;
            }
            contentLength += nulOffset;
        }
        const result = this.string(contentLength);
        // Consume the terminating NUL.
        this.byte();
        return result;
    }
    bytes(length) {
        const segment = this.segments[this.segmentIndex];
        if (this.offset + length <= segment.length) {
            // Zero-copy view into the backing segment; the parser never mutates
            // segments after they are handed in, so the returned buffer stays valid
            // for as long as the consumer keeps it.
            const result = segment.slice(this.offset, this.offset + length);
            this.advanceCursor(length);
            return result;
        }
        // The requested range spans segments: materialize one contiguous Buffer.
        // This only happens for messages cut across network reads; the result is
        // independent of the parser's queue and safe for the consumer to retain.
        const result = Buffer.allocUnsafe(length);
        let written = 0;
        while (written < length) {
            const current = this.segments[this.segmentIndex];
            const available = current.length - this.offset;
            const chunkLength = Math.min(available, length - written);
            current.copy(result, written, this.offset, this.offset + chunkLength);
            this.advanceCursor(chunkLength);
            written += chunkLength;
        }
        return result;
    }
    // Move the cursor forward by `bytes` within the current segment, crossing
    // into the next segment when the end of the current one is reached.
    advanceCursor(bytes) {
        this.offset += bytes;
        if (this.offset === this.segments[this.segmentIndex].length) {
            this.segmentIndex += 1;
            this.offset = 0;
        }
    }
    advance(length) {
        let remaining = length;
        while (remaining > 0) {
            const segment = this.segments[this.segmentIndex];
            const available = segment.length - this.offset;
            if (remaining < available) {
                this.offset += remaining;
                remaining = 0;
            }
            else {
                remaining -= available;
                this.segmentIndex += 1;
                this.offset = 0;
            }
        }
    }
    // Decode exactly `length` bytes that may span several segments. A streaming
    // TextDecoder reassembles multi-byte UTF-8 sequences split at segment edges
    // (Chinese characters and emoji can be 3-4 bytes long).
    readSpanningString(length) {
        const decoder = new TextDecoder(this.encoding);
        let result = '';
        let remaining = length;
        while (remaining > 0) {
            const segment = this.segments[this.segmentIndex];
            const available = segment.length - this.offset;
            const chunkLength = Math.min(available, remaining);
            result += decoder.decode(segment.subarray(this.offset, this.offset + chunkLength), { stream: true });
            this.advanceCursor(chunkLength);
            remaining -= chunkLength;
        }
        result += decoder.decode();
        return result;
    }
}
exports.BufferReader = BufferReader;
//# sourceMappingURL=buffer-reader.js.map