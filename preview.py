from io import BytesIO
import struct
import fitdecode


def definition(local, fields):
    return struct.pack('<BBBH B', 0x40 | local, 0, 0, 20, len(fields)) + b''.join(map(bytes, fields))


timestamp = 600003199
body = (definition(0, [(253, 4, 0x86), (3, 1, 2)]) +
        definition(1, [(3, 1, 2)]) + bytes([0]) + struct.pack('<IB', timestamp, 108) +
        bytes([0xa0 | ((timestamp + 1) % 32), 112]))
# A FIT checksum using the low-bit-first polynomial, written by the fixture itself.
header = struct.pack('<BBHI4s', 12, 16, 2100, len(body), b'.FIT')
crc = 0
for value in header + body:
    crc ^= value
    for _ in range(8):
        crc = (crc >> 1) ^ (0xa001 if crc & 1 else 0)

with fitdecode.FitReader(BytesIO(header + body + struct.pack('<H', crc)), processor=None) as reader:
    for record in reader:
        if record.frame_type == fitdecode.FIT_FRAME_DATA:
            print('record timestamp =', record.get_raw_value('timestamp'),
                  'reader timestamp =', reader.last_timestamp)
