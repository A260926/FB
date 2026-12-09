/**
 * Copyright (c) 2026 The xterm.js authors. All rights reserved.
 * @license MIT
 */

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
export class StringBuilder {
  private _units: Uint16Array;
  private _length: number = 0;

  constructor(initialCapacity: number = 256) {
    this._units = new Uint16Array(initialCapacity);
  }

  public get length(): number {
    return this._length;
  }

  public reset(): void {
    // Release the (possibly large) backing store instead of keeping it alive
    // until the next sequence reuses the builder.
    this._units = new Uint16Array(256);
    this._length = 0;
  }

  private _ensureCapacity(additionalUnits: number): void {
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
  public append(chunk: string): void {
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
  public appendUtf32(data: Uint32Array, start: number, end: number): void {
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
      } else {
        units[length++] = codePoint;
      }
    }
    this._length = length;
  }

  public toString(): string {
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
    const parts: string[] = [];
    for (let i = 0; i < this._length; i += BLOCK) {
      const end = Math.min(i + BLOCK, this._length);
      parts.push(String.fromCharCode(...units.subarray(i, end)));
    }
    return parts.join('');
  }
}

/**
 * String builder that rejects payloads larger than a fixed limit.
 * The limit is counted in UTF-16 code units (a non-BMP character counts as
 * two), matching `String.length` and the parser payload limit.
 */
export class LimitedStringBuilder {
  private readonly _builder = new StringBuilder();

  constructor(private readonly _limit: number) { }

  public get length(): number {
    return this._builder.length;
  }

  public get limit(): number {
    return this._limit;
  }

  public reset(): void {
    this._builder.reset();
  }

  /**
   * @returns true if the limit was exceeded (buffer is cleared in that case)
   */
  public append(chunk: string): boolean {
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
  public appendUtf32(data: Uint32Array, start: number, end: number): boolean {
    this._builder.appendUtf32(data, start, end);
    if (this._builder.length > this._limit) {
      this._builder.reset();
      return true;
    }
    return false;
  }

  public toString(): string {
    return this._builder.toString();
  }
}
