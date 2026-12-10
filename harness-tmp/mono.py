import struct, os, sys
def offsets(d):
    osz, rsz, nobj, root, offtab = struct.unpack('>6xBBQQQ', d[-32:])
    return [int.from_bytes(d[offtab+i*osz:offtab+(i+1)*osz], 'big') for i in range(nobj)], offtab, nobj
base = sys.argv[1]
names = sorted(os.listdir(base + '/tests/data')) + sorted(os.listdir(base + '/fuzz/samples'))
dirs = ['tests/data'] * len(sorted(os.listdir(base + '/tests/data'))) + ['fuzz/samples'] * len(sorted(os.listdir(base + '/fuzz/samples')))
for sub, name in zip(dirs, names):
    f = base + '/' + sub + '/' + name
    d = open(f, 'rb').read()
    if d[:8] != b'bplist00' or len(d) < 40:
        continue
    try:
        offs, offtab, nobj = offsets(d)
    except Exception as e:
        print(name, "trailer parse err", e)
        continue
    mono = all(offs[i] < offs[i+1] for i in range(len(offs)-1))
    inrange = all(8 <= o < len(d)-32 for o in offs)
    print(f"{name:45s} n={nobj:6d} monotonic={mono} offsets_in_bounds={inrange}")
