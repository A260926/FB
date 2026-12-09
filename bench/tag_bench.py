#!/usr/bin/env python3
"""Tagging benchmark for pycrfsuite.

Trains a small NER-style model on a synthetic corpus, then
  1) tags a stream of short sentences one request at a time (online service
     pattern) and reports CPU time per token;
  2) tags one long document as a single sequence and reports how much the
     process peak RSS grew while doing so.

Run from the repository root after building the extension (./build.sh):
    python3 bench/tag_bench.py
"""
import gc
import os
import random
import resource
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import pycrfsuite  # noqa: E402

POS = ["NN", "NNS", "NNP", "VB", "VBD", "JJ", "DT", "IN", "CD", "RB", "PRP", "CC"]
LABELS = ["B-PER", "I-PER", "B-ORG", "I-ORG", "B-LOC", "I-LOC", "B-MISC", "I-MISC"]


def make_vocab(rng, n):
    vocab = []
    for _ in range(n):
        w = "".join(rng.choice("abcdefghijklmnopqrstuvwxyz") for _ in range(rng.randint(2, 10)))
        r = rng.random()
        if r < 0.22:
            w = w.title()
        elif r < 0.27:
            w = w.upper()
        elif r < 0.32:
            w = str(rng.randint(0, 99999))
        vocab.append(w)
    return vocab


def make_sentence(rng, vocab, n):
    words = [rng.choice(vocab) for _ in range(n)]
    tags = [rng.choice(POS) for _ in range(n)]
    labels = []
    prev = "O"
    for w in words:
        if w.istitle() or w.isupper():
            kind = rng.choice(["PER", "ORG", "LOC", "MISC"])
            lab = ("I-" if prev != "O" and prev[2:] == kind else "B-") + kind
        else:
            lab = "O"
        labels.append(lab)
        prev = lab
    return words, tags, labels


def word2features(words, tags, i):
    w, p = words[i], tags[i]
    f = {
        "bias": 1.0,
        "word.lower()": w.lower(),
        "word[-3:]": w[-3:],
        "word[-2:]": w[-2:],
        "word.isupper()": w.isupper(),
        "word.istitle()": w.istitle(),
        "word.isdigit()": w.isdigit(),
        "postag": p,
        "postag[:2]": p[:2],
    }
    if i > 0:
        w1, p1 = words[i - 1], tags[i - 1]
        f.update({
            "-1:word.lower()": w1.lower(),
            "-1:word.istitle()": w1.istitle(),
            "-1:word.isupper()": w1.isupper(),
            "-1:postag": p1,
            "-1:postag[:2]": p1[:2],
        })
    else:
        f["BOS"] = True
    if i < len(words) - 1:
        w1, p1 = words[i + 1], tags[i + 1]
        f.update({
            "+1:word.lower()": w1.lower(),
            "+1:word.istitle()": w1.istitle(),
            "+1:word.isupper()": w1.isupper(),
            "+1:postag": p1,
            "+1:postag[:2]": p1[:2],
        })
    else:
        f["EOS"] = True
    return f


def sent2features(s):
    words, tags, _ = s
    return [word2features(words, tags, i) for i in range(len(words))]


def peak_rss_bytes():
    r = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    return r if sys.platform == "darwin" else r * 1024


def main():
    rng = random.Random(2026)
    vocab = make_vocab(rng, 4000)
    train = [make_sentence(rng, vocab, rng.randint(6, 32)) for _ in range(1500)]
    with tempfile.TemporaryDirectory() as tmp:
        model = os.path.join(tmp, "ner.crfsuite")
        trainer = pycrfsuite.Trainer(verbose=False)
        for s in train:
            trainer.append(sent2features(s), s[2])
        trainer.set_params({"c1": 0.1, "c2": 0.01, "max_iterations": 40})
        trainer.train(model)

        tagger = pycrfsuite.Tagger()
        tagger.open(model)

        requests = [sent2features(make_sentence(rng, vocab, rng.randint(6, 32))) for _ in range(4000)]
        ntok = sum(len(x) for x in requests)
        t0 = time.process_time()
        tagged = 0
        for x in requests:
            tagged += len(tagger.tag(x))
        dt = time.process_time() - t0
        print("short sentences: %d requests, %d tokens, %.3f s CPU, %.2f us/token"
              % (len(requests), tagged, dt, dt / ntok * 1e6))

        doc = sent2features(make_sentence(rng, vocab, 60000))
        nattr = sum(len(f) for f in doc)
        gc.collect()
        before = peak_rss_bytes()
        t0 = time.process_time()
        labels = tagger.tag(doc)
        dt = time.process_time() - t0
        grew = peak_rss_bytes() - before
        print("long document: %d tokens, %d attributes, %.3f s CPU, peak RSS grew %.1f MiB"
              % (len(labels), nattr, dt, grew / 2.0 ** 20))
        tagger.close()


if __name__ == "__main__":
    main()
