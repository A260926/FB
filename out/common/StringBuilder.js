"use strict";
/**
 * Copyright (c) 2026 The xterm.js authors. All rights reserved.
 * @license MIT
 */
Object.defineProperty(exports, "__esModule", { value: true });
exports.LimitedStringBuilder = exports.StringBuilder = void 0;
/**
 * Accumulates string data from multiple chunks without O(n²) concatenation
 * and without retaining one heap object per code unit / per chunk.
 *
 * The payload is packed into a growable Uint16Array of UTF-16 code units
 * (a non-BMP codepoint is encoded as a surrogate pair of two units, which is
 * exactly how `String.length` counts). The footprint of the accumulated
 * payload is therefore linear in the payload size and independent of how
 * the input was fragmented:
 *  - storing decoded chunk strings in an array kept every chunk string alive,
 *    and chunk strings built with repeated `+` concatenation are ConsStrings
 *    with one 32-byte node per code unit;
 *  - with one-byte chunks the chunk array itself held one entry per code
 *    unit (~8 bytes per unit).
 * Both made the retained JS heap grow by several bytes per payload code
 * unit and varied with the chunk size.
 */
class StringBuilder {
    constructor(initialCapacity = 256) {
        this._length = 0;
        this._units = new Uint16Array(initialCapacity);
    }
    get length() {
        return this._length;
    }
    reset() {
        // Release the (possibly large) backing store instead of keeping it alive
        // until the next sequence reuses the builder.
        this._units = new Uint16Array(256);
        this._length = 0;
    }
    _ensureCapacity(additionalUnits) {
        const required = this._length + additionalUnits;
        if (required <= this._units.length) {
            return;
        }
        let capacity = this._units.length || 256;
        while (capacity < required) {
            capacity <<= 1;
        }
        const next = new Uint16Array(capacity);
        next.set(this._units.subarray(0, this._length));
        this._units = next;
    }
    /**
     * Append a JS string; its UTF-16 code units are copied verbatim.
     */
    append(chunk) {
        this._ensureCapacity(chunk.length);
        const units = this._units;
        let length = this._length;
        for (let i = 0; i < chunk.length; i++) {
            units[length++] = chunk.charCodeAt(i);
        }
        this._length = length;
    }
    /**
     * Append UTF-32 codepoints from a parser buffer, encoding them as UTF-16
     * code units (surrogate pairs for codepoints above the BMP).
     */
    appendUtf32(data, start, end) {
        let additional = 0;
        for (let i = start; i < end; i++) {
            additional += data[i] > 0xFFFF ? 2 : 1;
        }
        this._ensureCapacity(additional);
        const units = this._units;
        let length = this._length;
        for (let i = start; i < end; i++) {
            let codePoint = data[i];
            if (codePoint > 0xFFFF) {
                // same conversion as stringFromCodePoint / utf32ToString
                codePoint -= 0x10000;
                units[length++] = (codePoint >> 10) + 0xD800;
                units[length++] = (codePoint & 0x3FF) + 0xDC00;
            }
            else {
                units[length++] = codePoint;
            }
        }
        this._length = length;
    }
    toString() {
        if (this._length === 0) {
            return '';
        }
        const units = this._units;
        // Convert in bounded blocks: a single fromCharCode call with millions of
        // arguments would hit argument limits, and block-wise conversion keeps
        // the produced string flat instead of building a ConsString rope.
        const BLOCK = 0x2000;
        if (this._length <= BLOCK) {
            return String.fromCharCode(...units.subarray(0, this._length));
        }
        const parts = [];
        for (let i = 0; i < this._length; i += BLOCK) {
            const end = Math.min(i + BLOCK, this._length);
            parts.push(String.fromCharCode(...units.subarray(i, end)));
        }
        return parts.join('');
    }
}
exports.StringBuilder = StringBuilder;
/**
 * String builder that rejects payloads larger than a fixed limit.
 * The limit is counted in UTF-16 code units (a non-BMP character counts as
 * two), matching `String.length` and the parser payload limit.
 */
class LimitedStringBuilder {
    constructor(_limit) {
        this._limit = _limit;
        this._builder = new StringBuilder();
    }
    get length() {
        return this._builder.length;
    }
    get limit() {
        return this._limit;
    }
    reset() {
        this._builder.reset();
    }
    /**
     * @returns true if the limit was exceeded (buffer is cleared in that case)
     */
    append(chunk) {
        this._builder.append(chunk);
        if (this._builder.length > this._limit) {
            this._builder.reset();
            return true;
        }
        return false;
    }
    /**
     * Append parser UTF-32 codepoints directly.
     * @returns true if the limit was exceeded (buffer is cleared in that case)
     */
    appendUtf32(data, start, end) {
        this._builder.appendUtf32(data, start, end);
        if (this._builder.length > this._limit) {
            this._builder.reset();
            return true;
        }
        return false;
    }
    toString() {
        return this._builder.toString();
    }
}
exports.LimitedStringBuilder = LimitedStringBuilder;
