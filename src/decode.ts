/**
 * Incremental UTF-8 decoding for byte chunks handed to ``SaxesParser.write``.
 *
 * Network and file streams hand us arbitrary byte slices, so a multi-byte
 * sequence may be cut anywhere. We only decode the longest prefix that ends on
 * a sequence boundary and keep the remaining bytes for the next call.
 */
export class Utf8ChunkDecoder {
  private pending: Uint8Array | null = null;
  private readonly decoder = new TextDecoder("utf-8", { ignoreBOM: true });

  decode(bytes: Uint8Array): string {
    let buf = bytes;
    if (this.pending !== null) {
      buf = new Uint8Array(this.pending.length + bytes.length);
      buf.set(this.pending);
      buf.set(bytes, this.pending.length);
      this.pending = null;
    }

    const cut = completePrefixLength(buf);
    if (cut < buf.length) {
      this.pending = buf.slice(cut);
    }

    return cut === 0 ? "" : this.decoder.decode(buf.subarray(0, cut));
  }

  /**
   * Decode whatever is left at the end of the stream. Incomplete sequences
   * become U+FFFD, like any other malformed input.
   */
  flush(): string {
    const { pending } = this;
    this.pending = null;
    return pending === null ? "" : this.decoder.decode(pending);
  }
}

/**
 * Number of bytes in the sequence introduced by ``lead``. Continuation bytes
 * yield 0.
 */
function sequenceLength(lead: number): number {
  if (lead < 0x80) {
    return 1;
  }

  if (lead >= 0xE0) {
    return 3;
  }

  if (lead >= 0xC0) {
    return 2;
  }

  return 0;
}

/**
 * Length of the longest prefix of ``buf`` which does not end in the middle of a
 * UTF-8 sequence.
 */
function completePrefixLength(buf: Uint8Array): number {
  const end = buf.length;
  // A sequence is at most 4 bytes long so its lead byte is at most 3 bytes
  // before the end.
  for (let back = 1; back <= 3 && back <= end; back++) {
    const b = buf[end - back];
    if ((b & 0xC0) !== 0x80) {
      return back < sequenceLength(b) ? end - back : end;
    }
  }

  return end;
}
