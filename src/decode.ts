/**
 * Incremental UTF-8 decoding for byte chunks handed to ``SaxesParser.write``.
 *
 * Network and file streams hand us arbitrary byte slices, so a multi-byte
 * sequence may be cut anywhere (a CJK character or emoji is 3-4 bytes). The
 * WHATWG ``TextDecoder`` supports a streaming mode:
 *
 *   - ``decode(chunk, { stream: true })`` returns only the complete code
 *     points in ``chunk`` and keeps a trailing incomplete sequence internally;
 *   - a final ``decode()`` flushes the remainder, turning an incomplete
 *     sequence into U+FFFD like any other malformed input.
 *
 * This replaces the previous hand-rolled prefix scan (whose length table did
 * not cover 4-byte leads, so an astral character split after its third byte
 * was decoded as two replacement characters) and avoids per-chunk buffer
 * copies. ``ignoreBOM`` preserves the previous behavior of dropping a leading
 * UTF-8 BOM even when its bytes are split across chunks.
 */
export class Utf8ChunkDecoder {
  private readonly decoder = new TextDecoder("utf-8", { ignoreBOM: true });

  decode(bytes: Uint8Array): string {
    return this.decoder.decode(bytes, { stream: true });
  }

  /**
   * Decode whatever is left at the end of the stream. Incomplete sequences
   * become U+FFFD, like any other malformed input.
   */
  flush(): string {
    return this.decoder.decode();
  }
}
