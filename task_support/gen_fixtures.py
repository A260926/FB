#!/usr/bin/env python3
"""Deterministically derive regression MPEG-2 elementary streams.

The two clips produced here are bit-level edits of task_support/bff.m2v,
which is a 64x48 YUV420 frame-picture stream with I/P/B reordering whose two
fields have strongly separated luma levels (even rows dark, odd rows bright).

Neither edit changes any reconstruction syntax, so the decoded YUV with
deinterlacing disabled is identical to the source clip. Only picture coding
extension display flags are flipped:

  tff.m2v    - every picture keeps progressive_frame=0 but gets
               top_field_first=1, so the even (dark) rows are the first field.
  mixed.m2v  - pictures alternate between progressive_frame=1 (pass through
               untouched) and interlaced in display order, keeping
               bottom-field-first; the stream still contains B pictures and
               its last pictures arrive through the drain/flush path.

Run: python3 task_support/gen_fixtures.py
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))


class BitWriter:
    def __init__(self, data):
        self.d = bytearray(data)
        self.pos = 0  # bit offset from start

    def bit(self):
        b = (self.d[self.pos >> 3] >> (7 - (self.pos & 7))) & 1
        self.pos += 1
        return b

    def put_bit(self, v):
        byte = self.pos >> 3
        shift = 7 - (self.pos & 7)
        if v:
            self.d[byte] |= 1 << shift
        else:
            self.d[byte] &= ~(1 << shift)
        self.pos += 1

    def bits(self, n):
        v = 0
        for _ in range(n):
            v = (v << 1) | self.bit()
        return v

    def put_bits(self, n, v):
        for i in range(n - 1, -1, -1):
            self.put_bit((v >> i) & 1)


def start_codes(data):
    out = []
    i = 0
    n = len(data)
    while i < n - 3:
        if data[i] == 0 and data[i + 1] == 0 and data[i + 2] == 1:
            out.append((data[i + 3], i + 4))  # code, payload start byte
            i += 4
        else:
            i += 1
    return out


def pic_coding_ext_offsets(data):
    """Byte/bit payload offsets of every picture coding extension."""
    result = []
    for code, payload in start_codes(data):
        if code != 0xB5:
            continue
        bw = BitWriter(data)
        bw.pos = payload * 8
        if bw.bits(4) == 0x8:  # picture coding extension identifier
            result.append(payload)
    return result


def picture_temp_refs(data):
    """Coding-order list of (payload byte, temporal_reference)."""
    refs = []
    for code, payload in start_codes(data):
        if code == 0x00:
            bw = BitWriter(data)
            bw.pos = payload * 8
            refs.append((payload, bw.bits(10)))
    return refs


def edit_pic_coding_ext(bw, payload, top_field_first=None, progressive_frame=None):
    bw.pos = payload * 8
    bw.bits(4)                       # extension start code identifier
    bw.bits(16)                      # four f_code values
    bw.bits(2)                       # intra_dc_precision
    bw.bits(2)                       # picture_structure
    tff_pos = bw.pos
    tff = bw.bit()                   # top_field_first
    bw.bit()                         # frame_pred_frame_dct
    bw.bit()                         # concealment_motion_vectors
    bw.bit()                         # q_scale_type
    bw.bit()                         # intra_vlc_format
    bw.bit()                         # alternate_scan
    bw.bit()                         # repeat_first_field
    bw.bit()                         # chroma_420_type
    prog_pos = bw.pos
    prog = bw.bit()                  # progressive_frame
    if top_field_first is not None:
        bw.pos = tff_pos
        bw.put_bit(top_field_first)
    if progressive_frame is not None:
        bw.pos = prog_pos
        bw.put_bit(progressive_frame)
    return tff, prog


def main():
    src = open(os.path.join(HERE, 'bff.m2v'), 'rb').read()

    # ---- tff.m2v: same interlaced content, top field first ----------------
    tff = BitWriter(src)
    for payload in pic_coding_ext_offsets(src):
        edit_pic_coding_ext(tff, payload, top_field_first=1)
    with open(os.path.join(HERE, 'tff.m2v'), 'wb') as f:
        f.write(bytes(tff.d))

    # ---- mixed.m2v: per display-order progressive/interlaced flags --------
    # Display order flags. Index is the temporal_reference (display order).
    # I = interlaced, P = progressive. Frames 6 and 7 are drain/flush outputs.
    display_progressive = {
        0: False,  # first output is interlaced: no-previous-field fallback
        1: True,   # progressive picture breaks the interlaced run
        2: False,  # interlaced after progressive: fallback again
        3: True,
        4: False,  # interlaced after progressive: fallback
        5: False,  # interlaced after interlaced: weave history is available
        6: True,   # progressive, delivered while draining
        7: False,  # interlaced, last drained frame after a progressive one
    }
    refs = picture_temp_refs(src)
    ext_payloads = pic_coding_ext_offsets(src)
    assert len(refs) == len(ext_payloads) == len(display_progressive) == 8
    mixed = BitWriter(src)
    # Both lists are in coding order and describe the same eight pictures.
    for ext_payload, (_, temp_ref) in zip(ext_payloads, refs):
        is_prog = display_progressive[temp_ref]
        edit_pic_coding_ext(mixed, ext_payload,
                            top_field_first=0,  # bottom field first
                            progressive_frame=1 if is_prog else 0)
    with open(os.path.join(HERE, 'mixed.m2v'), 'wb') as f:
        f.write(bytes(mixed.d))

    print('wrote tff.m2v and mixed.m2v')


if __name__ == '__main__':
    main()
