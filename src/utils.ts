import { MAX_LENGTH_LENGTH } from './constants.ts'
import type { Uint8ArrayList } from 'uint8arraylist'

export function isAsyncIterable <T> (thing: any): thing is AsyncIterable<T> {
  return thing[Symbol.asyncIterator] != null
}

/**
 * Reads an unsigned varint from the start of `list` without throwing when the
 * list does not yet hold the whole varint. Returns the decoded value, or -1 if
 * more bytes are needed. The number of bytes the varint occupied is stored in
 * `readVarint.bytes`.
 */
export function readVarint (list: Uint8ArrayList): number {
  let value = 0
  let read = 0

  // position is the offset across the whole list, so the weight of a byte
  // depends on its position in the varint itself, not in the buffer it
  // happens to arrive in
  for (const buf of list) {
    for (let i = 0; i < buf.byteLength && read < MAX_LENGTH_LENGTH; i++) {
      const byte = buf[i]
      value += (byte & 0x7f) * 2 ** (7 * read)
      read++

      if (byte < 0x80) {
        readVarint.bytes = read
        return value
      }
    }
  }

  return -1
}
readVarint.bytes = 0
