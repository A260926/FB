#!/usr/bin/env python3
"""Synthetic multilingual training text with a long-tailed word distribution.

usage: make_corpus.py OUT [--lines N] [--seed S] [--cjk-ratio R] [--cjk-len MIN:MAX]
"""
import argparse, bisect, itertools, random

def zipf_table(n, s):
    w = [1.0 / (i + 1) ** s for i in range(n)]
    return list(itertools.accumulate(w))

def draw(rng, items, cum):
    return items[bisect.bisect_left(cum, rng.random() * cum[-1])]

def lexicon(rng, onsets, nuclei, codas, n, max_syl):
    out, seen = [], set()
    while len(out) < n:
        k = rng.choice(range(1, max_syl + 1))
        w = ''.join(rng.choice(onsets) + rng.choice(nuclei) + rng.choice(codas) for _ in range(k))
        if w not in seen:
            seen.add(w); out.append(w)
    return out

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out')
    ap.add_argument('--lines', type=int, default=20000)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--cjk-ratio', type=float, default=0.3)
    ap.add_argument('--cjk-len', default='40:400')
    a = ap.parse_args()
    rng = random.Random(a.seed)
    lo, hi = map(int, a.cjk_len.split(':'))
    latin = lexicon(rng, list('bcdfghjklmnprstvwz') + ['st', 'tr', 'ch', 'sh', 'pl', ''],
                    list('aeiou') + ['ou', 'ea', 'ai'], ['', '', 'n', 'r', 's', 'l', 't', 'ng'], 30000, 4)
    suffix = ['', '', '', 's', 'ed', 'ing', 'er', 'ly', 'tion', 'ness']
    cyr = lexicon(rng, list('бвгдзклмнпрстфхчш') + [''], list('аеиоуыя'), ['', '', 'н', 'р', 'й', 'ть'], 12000, 4)
    cjk_chars = [chr(c) for c in range(0x4E00, 0x4E00 + 3500)]
    kana = [chr(c) for c in range(0x3041, 0x3094)]
    ccum = zipf_table(len(cjk_chars), 1.05)
    cjk_words = []
    for _ in range(9000):
        k = rng.choice([1, 2, 2, 2, 3, 3, 4])
        cjk_words.append(''.join(draw(rng, cjk_chars, ccum) for _ in range(k)))
    lat_cum, cyr_cum, cw_cum = zipf_table(len(latin), 1.1), zipf_table(len(cyr), 1.1), zipf_table(len(cjk_words), 1.08)
    with open(a.out, 'w', encoding='utf-8') as f:
        for _ in range(a.lines):
            r = rng.random()
            if r < a.cjk_ratio:
                n, buf = rng.randint(lo, hi), []
                while sum(map(len, buf)) < n:
                    t = rng.random()
                    if t < 0.75: buf.append(draw(rng, cjk_words, cw_cum))
                    elif t < 0.93: buf.append(''.join(rng.choice(kana) for _ in range(rng.randint(1, 3))))
                    elif t < 0.97: buf.append('、' if rng.random() < 0.7 else '。')
                    else: buf.append(str(rng.randint(0, 2099)))
                f.write(''.join(buf) + '\n')
            elif r < a.cjk_ratio + (1 - a.cjk_ratio) * 0.25:
                n = rng.randint(4, 30)
                f.write(' '.join(draw(rng, cyr, cyr_cum) for _ in range(n)) + '.\n')
            else:
                n = rng.randint(4, 40)
                ws = [draw(rng, latin, lat_cum) + rng.choice(suffix) for _ in range(n)]
                if rng.random() < 0.3: ws[0] = ws[0].capitalize()
                if rng.random() < 0.1: ws.insert(rng.randint(0, n), str(rng.randint(1, 99999)))
                f.write(' '.join(ws) + rng.choice(['.', '.', ',', '?', '!']) + '\n')

if __name__ == '__main__':
    main()
