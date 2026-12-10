import random, os
OUT = os.environ["TMPDIR"] + "/spmbench"
random.seed(20261212)
HAN=(0x4E00,0x9FA0);HIRA=(0x3040,0x309F);KATA=(0x30A0,0x30FF)
LATIN="abcdefghijklmnopqrstuvwxyz"
CYR="".join(chr(c) for c in range(0x410,0x450))
def cjk_char():
    r=random.random()
    if r<0.75: return chr(random.randint(*HAN))
    if r<0.875: return chr(random.randint(*HIRA))
    return chr(random.randint(*KATA))
def cjk_run(n): return "".join(cjk_char() for _ in range(n))
def latin_word(): return "".join(random.choice(LATIN) for _ in range(random.randint(2,10)))
def cyr_word(): return "".join(random.choice(CYR) for _ in range(random.randint(2,10)))

# Corpus 2 redo: ~3.5MB, half of lines are 200-1000-char no-space CJK lines
N=1900
long_lines=[cjk_run(random.randint(200,1000)) for _ in range(N)]
long_bytes=sum(len(l.encode()) for l in long_lines)
short_lines=[]
while sum(len(l.encode()) for l in short_lines) < long_bytes:
    short_lines.append(" ".join((latin_word() if random.random()<0.7 else cyr_word())
                                for _ in range(random.randint(8,25))))
short_lines=short_lines[:N]
lines=long_lines+short_lines
random.shuffle(lines)
with open(OUT+"/corpus2_cjk_long.txt","w",encoding="utf-8") as f:
    f.write("\n".join(lines)+"\n")

# bump corpus1 toward 4.5MB
lines=open(OUT+"/corpus1_mix.txt",encoding="utf-8").read().splitlines()
cur=sum(len(l.encode()) for l in lines)
while cur < 4_450_000 and len(lines) < 12000:
    nl=cjk_run(random.randint(10,90))+" "+" ".join(latin_word() for _ in range(random.randint(2,8)))
    lines.append(nl); cur+=len(nl.encode())
with open(OUT+"/corpus1_mix.txt","w",encoding="utf-8") as f:
    f.write("\n".join(lines)+"\n")

for p in ("corpus1_mix.txt","corpus2_cjk_long.txt","corpus3_latcyr.txt"):
    fp=OUT+"/"+p
    print(p, os.path.getsize(fp), "bytes", sum(1 for _ in open(fp,encoding='utf-8')), "lines")
