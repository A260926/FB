import random, os

OUT = os.environ["TMPDIR"] + "/spmbench"
random.seed(20261211)

# Realistic skewed character pools (Zipf-like), keeping unique-char counts small
HAN_POOL = [chr(c) for c in range(0x4E00, 0x4E00 + 2600)]
HIRA_POOL = [chr(c) for c in range(0x3041, 0x3097)]
KATA_POOL = [chr(c) for c in range(0x30A1, 0x30F7)]
CJK_POOL = HAN_POOL + HIRA_POOL + KATA_POOL
# Zipf-ish weights
CJK_WEIGHTS = [1.0 / (i + 1) ** 1.05 for i in range(len(CJK_POOL))]
LATIN = "abcdefghijklmnopqrstuvwxyz"
CYR = "".join(chr(c) for c in range(0x410, 0x450))

def cjk_char():
    return random.choices(CJK_POOL, weights=CJK_WEIGHTS, k=1)[0]

def cjk_run(n): return "".join(cjk_char() for _ in range(n))
def latin_word(): return "".join(random.choice(LATIN) for _ in range(random.randint(2, 10)))
def cyr_word(): return "".join(random.choice(CYR) for _ in range(random.randint(2, 10)))

def write(path, lines):
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

# Corpus 1: 12000 lines, ~4.5MB, multilingual with long no-space CJK segments
lines = []
for _ in range(12000):
    parts = []
    for _ in range(random.randint(2, 5)):
        if random.random() < 0.55:
            parts.append(cjk_run(random.randint(10, 90)))
        else:
            parts.append(" ".join(latin_word() for _ in range(random.randint(2, 8))))
    lines.append(" ".join(parts))
cur = sum(len(l.encode()) for l in lines)
while cur < 4_450_000 and len(lines) < 12000:
    nl = cjk_run(random.randint(10, 90)) + " " + " ".join(latin_word() for _ in range(5))
    lines.append(nl); cur += len(nl.encode())
write(OUT + "/corpus1_mix.txt", lines[:12000])

# Corpus 2: ~3.5MB; half the lines are 200-1000 char no-space CJK long lines
N = 1900
long_lines = [cjk_run(random.randint(200, 1000)) for _ in range(N)]
long_bytes = sum(len(l.encode()) for l in long_lines)
short_lines = []
while sum(len(l.encode()) for l in short_lines) < long_bytes:
    short_lines.append(" ".join((latin_word() if random.random() < 0.7 else cyr_word())
                                for _ in range(random.randint(8, 25))))
short_lines = short_lines[:N]
lines = long_lines + short_lines
random.shuffle(lines)
write(OUT + "/corpus2_cjk_long.txt", lines)

# Corpus 3: ~3.6MB Latin/Cyrillic dominant
lines = []
while sum(len(l.encode()) for l in lines) < 3_600_000:
    lines.append(" ".join((latin_word() if random.random() < 0.6 else cyr_word())
                          for _ in range(random.randint(12, 30))))
write(OUT + "/corpus3_latcyr.txt", lines)

for p in ("corpus1_mix.txt", "corpus2_cjk_long.txt", "corpus3_latcyr.txt"):
    fp = OUT + "/" + p
    txt = open(fp, encoding="utf-8").read()
    print(p, os.path.getsize(fp), "bytes", txt.count("\n"), "lines",
          len(set(txt)), "unique chars")
