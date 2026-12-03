#!/usr/bin/env python3
# Build real MPEG-2 ES fixtures for IVTC replay tests using only the Python
# standard library (authoring tool; the delivered tests are C and read the
# committed .m2v files).
import os, sys, struct

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
FIX = os.path.join(ROOT, "fixtures")
GEN = os.path.dirname(os.path.abspath(__file__))

class BW:
    def __init__(self):
        self.bits = []
    def put(self, n, v):
        for k in range(n-1, -1, -1):
            self.bits.append((v >> k) & 1)
    def code(self, s):
        for c in s:
            self.bits.append(int(c))
    def bytes(self):
        b = bytearray()
        for i in range(0, len(self.bits), 8):
            byte = 0
            for j in range(8):
                byte = (byte << 1) | (self.bits[i+j] if i+j < len(self.bits) else 0)
            b.append(byte)
        return bytes(b)

def start_code(code):
    return b"\x00\x00\x01" + bytes([code])

# Standard MPEG-2 intra DC VLC codewords (canonical), size -> code
DC_LUM_CODES = {0:"100",1:"00",2:"01",3:"101",4:"110",5:"1110",6:"11110",
                7:"111110",8:"1111110",9:"11111110",10:"111111110",11:"111111111"}
DC_CHR_CODES = {0:"00",1:"01",2:"10",3:"110",4:"1110",5:"11110",6:"111110",
                7:"1111110",8:"11111110",9:"111111110",10:"111111111"}
EOB = "10"
MBA1 = "1"          # macroblock_address_increment = 1
MB_INTRA = "1"      # MB_I[1] plain intra

def dc_diff_bits(size, diff):
    # MPEG intra DC difference coding as consumed by libmpeg2's
    # get_*_dc_dct_diff: positive diffs are raw (MSB=1); negative diffs are
    # coded as diff + (2^size - 1) (a value with MSB=0). size = bit_length(|d|).
    if size == 0:
        return ""
    if diff >= 0:
        raw = diff
    else:
        raw = diff + (1 << size) - 1
    return format(raw, f"0{size}b")

def encode_dc(bw, chroma, diff):
    if diff == 0:
        size = 0
    else:
        size = abs(diff).bit_length()
    codes = DC_CHR_CODES if chroma else DC_LUM_CODES
    bw.code(codes[size])
    if size:
        bw.code(dc_diff_bits(size, diff))

def intra_constant_mb(bw, ydiff, cbdiff, crdiff, first):
    """One intra macroblock worth of slice bits (mode + 4Y + Cb + Cr).
    Intra DC prediction carries across MBs within a slice, so only the first
    MB of a slice codes nonzero DC levels; later MBs use size-0 DC diffs."""
    bw.code(MB_INTRA)
    yd = ydiff if first else 0
    cd = cbdiff if first else 0
    rd = crdiff if first else 0
    for blk in range(4):
        encode_dc(bw, False, yd if blk == 0 else 0)
        bw.code(EOB)
    encode_dc(bw, True, cd)
    bw.code(EOB)
    encode_dc(bw, True, rd)
    bw.code(EOB)

def slice_payload(width, ydiff, cbdiff, crdiff):
    """Build a slice for a field picture: one MB row, width/16 MBs."""
    bw = BW()
    bw.put(5, 4)          # quantizer_scale_code
    bw.put(1, 0)          # extra_bit_slice = 0
    nmb = width // 16
    for m in range(nmb):
        bw.code(MBA1)     # address increment 1 (first MB too, canonical)
        intra_constant_mb(bw, ydiff, cbdiff, crdiff, m == 0)
    return bw.bytes()

def sequence_header(w, h, frcode=4):
    # 12-bit w/h, aspect=1 (square-ish), framerate code 4 = 30000/1001
    b = bytearray()
    b += start_code(0xB3)
    b.append((w >> 4) & 0xFF)
    b.append(((w & 0xF) << 4) | ((h >> 8) & 0xF))
    b.append(h & 0xFF)
    b.append((1 << 4) | frcode)   # aspect 1, frame rate 4
    b += b"\xff\xff\xe0\x18"     # bitrate/vbv (same as witnesses)
    return bytes(b)

def sequence_extension():
    return start_code(0xB5) + bytes([0x14, 0x82, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00])

def gop():
    # closed GOP, timecode 0, pictures count 0 like witness first GOP
    return start_code(0xB8) + bytes([0x00, 0x08, 0x00, 0x40, 0x00])

def picture_header(tr, ptype=1):
    # temporal_reference 10 bits + coding_type 3 bits + vbv_delay 16
    b = BW()
    b.put(10, tr & 0x3FF)
    b.put(3, ptype)       # 1=I
    b.put(16, 0xFFFF)     # vbv_delay
    return start_code(0x00) + b.bytes()

def picture_coding_extension(structure, tff, rff=0, pffd=1, intra_vlc=0):
    # byte0: ext id 8 (high nibble) | f_code[0][0] low nibble (15 -> raw14)
    b0 = 0x8F
    b1 = 0xFF             # f codes all 15
    # b2: f_code[1][1] high nibble 15 | intra_dc_precision(2)=0 | picture_structure(2)
    b2 = 0xF0 | ((0 & 3) << 2) | (structure & 3)
    # b3: top_field_first(7) frame_pred_frame_dct(6) conceal(5) qscale(4)
    #     intra_vlc(3) alt_scan(2) repeat_first(1) ?(0)
    b3 = ((tff & 1) << 7) | ((pffd & 1) << 6) | ((intra_vlc & 1) << 3) | ((rff & 1) << 1)
    b4 = 0x00             # progressive_frame=0 (interlaced), chroma_420_type...
    return start_code(0xB5) + bytes([b0, b1, b2, b3, b4])

def field_picture(w, tr, structure, ydiff, cbdiff, crdiff):
    out = picture_header(tr, 1)
    tff = 1 if structure == 1 else 0  # TOP_FIELD sets TFF flag
    out += picture_coding_extension(structure, tff)
    payload = slice_payload(w, ydiff, cbdiff, crdiff)
    out += start_code(0x01) + payload
    return out

def build_field_stream(path, w, fields):
    """fields: list of (structure, ydiff, cbdiff, crdiff)."""
    out = sequence_header(w, 32)
    out += sequence_extension()
    out += gop()
    for idx, (st, yd, cd, rd) in enumerate(fields):
        out += field_picture(w, idx & 0x3FF, st, yd, cd, rd)
    out += start_code(0xB7)
    with open(path, "wb") as f:
        f.write(out)
    print("wrote", path, len(out), "bytes", len(fields), "field pictures")

def ydiff_for(v):
    return v - 128

def varied_field_values(f):
    # Keep DC diffs inside the short VLC ranges (luma size<=6, chroma size<=5)
    # so the hand-built slices only use the well-tested short DC code tables.
    y = 100 + 8 * f          # 100..156  (diff -28..+28)
    cb = 120 + 3 * f         # 120..141  (diff -8..+13)
    cr = 130 - 2 * f         # 130..116  (diff +2..-12)
    return ydiff_for(y), ydiff_for(cb), ydiff_for(cr)

def patch_rff(src, dst):
    """Set repeat_first_field bit (b3 bit1) in every frame picture coding ext."""
    d = bytearray(open(src, "rb").read())
    n = 0
    i = 0
    while True:
        j = d.find(b"\x00\x00\x01\xb5", i)
        if j < 0:
            break
        p = j + 4            # extension identifier byte = buffer[0]
        if (d[p] >> 4) == 8 and (d[p + 2] & 3) == 3:  # picture coding, FRAME
            d[p + 3] |= 0x02  # buffer[3] bit1 = repeat_first_field
            n += 1
        i = j + 4
    open(dst, "wb").write(d)
    print("wrote", dst, len(d), "bytes, patched RFF in", n, "pictures")

if __name__ == "__main__":
    mode = sys.argv[1] if len(sys.argv) > 1 else "probe"
    if mode == "probe":
        # single 16x16 TOP field, sweep ydiff passed as arg
        yd = int(sys.argv[2]) if len(sys.argv) > 2 else 0
        build_field_stream(os.path.join(GEN, "probe.m2v"), 16,
                            [(1, yd, 0, 0)])
    elif mode == "fields":
        # 8 field pictures = 4 TFF pairs at 32x32, distinct constant per field
        fields = []
        for f in range(8):
            st = 1 if f % 2 == 0 else 2   # TOP then BOTTOM
            yd, cd, rd = varied_field_values(f)
            fields.append((st, yd, cd, rd))
        build_field_stream(os.path.join(FIX, "ivtc-fields.m2v"), 32, fields)
    elif mode == "fields-bff":
        # 8 field pictures = 4 BFF pairs: BOTTOM first, TOP second
        fields = []
        for k in range(4):
            for f, st in ((2*k+1, 2), (2*k, 1)):
                yd, cd, rd = varied_field_values(f)
                fields.append((st, yd, cd, rd))
        build_field_stream(os.path.join(FIX, "ivtc-fields-bff.m2v"), 32, fields)
    elif mode == "rff":
        patch_rff(os.path.join(ROOT, "fixtures", "witness-a.m2v"),
                  os.path.join(FIX, "ivtc-rff.m2v"))
    elif mode == "fields-const":
        # 8 TFF field pictures, all neutral gray 128: every C and R is 0,
        # so the optimum is a pure cadence/tie exercise.
        fields = [(1 if f % 2 == 0 else 2, 0, 0, 0) for f in range(8)]
        build_field_stream(os.path.join(FIX, "ivtc-fields-const.m2v"), 32, fields)
