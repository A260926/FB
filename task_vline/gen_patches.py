#!/usr/bin/env python3
"""Generate Pd patches for the vline~/block~ host-time alignment tests.

Every patch drives a vline~ from the same envelope receiver "env" and taps
its raw signal output with a test-only [vprobe~] object (registered by the
C harness), so overlapped window outputs are observed per window execution
without the outlet~ summation step.

Configurations:
  plain    - vline~ at top level (ordinary gain chain), 48 kHz, 64/tick
  ov2/ov4  - subpatch with block~ 64 2 / 64 4
  big      - subpatch with block~ 256 1 (larger local block)
  up2      - subpatch with block~ 64 1 2 (integer upsampling x2)
  down2    - subpatch with block~ 64 1 0.5 (integer downsampling /2)
The "rebuild" variants add a "blkctl" receiver feeding block~ so its
geometry can be changed at run time (DSP graph rebuild).
"""
import os
import sys

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "patches")


def header(w=480, h=300, name=0):
    return [f"#N canvas 0 0 {w} {h} {name};"]


def obj(x, y, text):
    return f"#X obj {x} {y} {text};"


def connect(a, ao, b, bi):
    return f"#X connect {a} {ao} {b} {bi};"


def plain_patch():
    """Ordinary gain chain: r env -> vline~ -> vprobe~ (+dac~)."""
    L = header()
    L += [obj(20, 20, "r env"),
          obj(20, 60, "vline~"),
          obj(20, 100, "vprobe~ plain"),
          obj(20, 140, "dac~ 1"),
          obj(200, 20, "r envstop")]
    L += [connect(0, 0, 1, 0),
          connect(1, 0, 2, 0),
          connect(1, 0, 3, 0),
          connect(4, 0, 1, 0)]
    return "\n".join(L) + "\n"


def sub_patch(blockargs, rebuild=False):
    """Top patch with one pd subpatch whose internal block is blockargs."""
    L = header()
    # subcanvas: name index 1
    sub = [f"#N canvas 0 0 400 260 1 sub;"]
    if rebuild:
        sub += [obj(20, 20, "r blkctl"),
                obj(20, 60, f"block~ {blockargs}"),
                obj(20, 110, "r env"),
                obj(20, 150, "vline~"),
                obj(20, 190, "vprobe~ sub"),
                obj(200, 110, "r envstop")]
        sub += [connect(0, 0, 1, 0),   # blkctl -> block~ (set/float msgs)
                connect(2, 0, 3, 0),
                connect(3, 0, 4, 0),
                connect(5, 0, 3, 0)]
    else:
        sub += [obj(20, 20, f"block~ {blockargs}"),
                obj(20, 70, "r env"),
                obj(20, 110, "vline~"),
                obj(20, 150, "vprobe~ sub"),
                obj(200, 70, "r envstop")]
        sub += [connect(1, 0, 2, 0),
                connect(2, 0, 3, 0),
                connect(4, 0, 2, 0)]
    sub.append("#X restore 40 40 pd sub;")
    L += sub
    return "\n".join(L) + "\n"


CONFIGS = {
    "plain": None,
    "identity": "64 1 1 0",   # same geometry as parent: reblock=0 path
    "ov2": "64 2 1 0",
    "ov4": "64 4 1 0",
    "big": "256 1 1 0",
    "up2": "64 1 2 0",
    "down2": "64 1 0.5 0",
    "ov4_rebuild": "64 4 1 0",
}


def nested_patch():
    """Two nested block~ 64 2 subcanvases (total 4x overlap) with vline~."""
    L = header()
    L.append("#N canvas 0 0 420 280 1 outer;")
    L.append(obj(20, 20, "block~ 64 2 1 0"))
    L.append("#N canvas 0 0 380 260 2 inner;")
    L += [obj(20, 20, "block~ 64 2 1 0"),
          obj(20, 70, "r env"),
          obj(20, 110, "vline~"),
          obj(20, 150, "vprobe~ nested"),
          obj(200, 70, "r envstop")]
    L += [connect(1, 0, 2, 0),
          connect(2, 0, 3, 0),
          connect(4, 0, 2, 0)]
    L.append("#X restore 60 80 pd inner;")
    L.append("#X restore 40 40 pd outer;")
    return "\n".join(L) + "\n"


def main():
    os.makedirs(OUT, exist_ok=True)
    for name, args in CONFIGS.items():
        if args is None:
            text = plain_patch()
        else:
            text = sub_patch(args, rebuild=name.endswith("rebuild"))
        with open(os.path.join(OUT, name + ".pd"), "w") as f:
            f.write(text)
        print("wrote", name + ".pd")
    with open(os.path.join(OUT, "nested.pd"), "w") as f:
        f.write(nested_patch())
    print("wrote nested.pd")


if __name__ == "__main__":
    sys.exit(main())
