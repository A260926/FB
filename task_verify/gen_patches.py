#!/usr/bin/env python3
"""Generate headless libpd comparison patches for the vline~ overlap task.

Each patch contains two vline~ chains driven by the same control symbols
(so one libpd_float("env", ...) reaches both via Pd's bindlist broadcast):

  chain A (reference): top-level [r env] -> [vline~] -> [tap~ A] -> [dac~ 1]
  chain B (subject)  : inside a [pd ovl] subpatch holding
                       [block~ M O U D], [r env/envdur/envdel] ->
                       [vline~] -> [tap~ B] -> [outlet~] (so the graph
                       shape matches the FFT-subpatch scenario)

A [r blkctl] -> [msg set $1 $2 $3 $4] -> block~ inlet allows rebuilding the
DSP graph with new block parameters at runtime (block~ set suspends and
resumes DSP).

Usage: gen_patches.py <outdir>
"""
import os
import sys


class Canvas:
    def __init__(self, name=None, visible=0, x=0, y=0, w=700, h=500):
        self.name = name
        self.visible = visible
        self.x, self.y, self.w, self.h = x, y, w, h
        self.lines = []          # raw body lines (objects/connects)
        self.idx = 0             # gl_list position counter: every
                                 # #X obj / #X msg / #X text line creates
                                 # a glist gobj and consumes one connect index
        self.objects = {}        # key -> connect index

    def _alloc(self):
        i = self.idx
        self.idx += 1
        return i

    def obj(self, key, x, y, text):
        idx = self._alloc()
        self.objects[key] = idx
        self.lines.append(f"#X obj {x} {y} {text};")
        return idx

    def msg(self, key, x, y, text):
        idx = self._alloc()
        self.objects[key] = idx
        self.lines.append(f"#X msg {x} {y} {text};")
        return idx

    def connect(self, src, sout, dst, din):
        si = self.objects[src] if isinstance(src, str) else src
        di = self.objects[dst] if isinstance(dst, str) else dst
        self.lines.append(f"#X connect {si} {sout} {di} {din};")

    def text(self, x, y, text, w=None):
        self._alloc()  # comment is a t_text gobj in gl_list
        suffix = f", {w}" if w is not None else ""
        self.lines.append(f"#X text {x} {y} {text}{suffix};")

    def render_header(self):
        if self.name is None:
            return f"#N canvas 0 0 {self.w} {self.h} 12;\n"
        return (f"#N canvas {self.x} {self.y} {self.w} {self.h} {self.name} "
                f"{self.visible} 0;\n")

    def render_restore(self, rx, ry):
        return f"#X restore {rx} {ry} pd {self.name};\n"


def build_patch(path, M, O, U, D, with_outlet=True):
    top = Canvas(w=900, h=620)
    top.lines.append("#X declare -stdpath ./;")
    top.text(20, 8, f"vline timing compare  block~ {M} {O} {U} {D}")

    # control receivers (broadcast to both chains; the ones inside the
    # subpatch bind the same symbols too)
    top.obj("r_env", 20, 40, "r env")
    top.obj("r_dur", 20, 70, "r envdur")
    top.obj("r_del", 20, 100, "r envdel")
    top.obj("r_stop", 20, 130, "r stopall")
    top.msg("stopmsg", 20, 160, "stop")
    top.obj("r_blk", 20, 200, "r blkctl")
    top.msg("setmsg", 20, 230, "set \\$1 \\$2 \\$3 \\$4")

    # chain A: ordinary top-level gain chain
    top.obj("vlA", 220, 60, "vline~")
    top.obj("tapA", 220, 130, "tap~ 1")
    top.obj("dac", 220, 200, "dac~ 1")

    top.connect("r_env", 0, "vlA", 0)
    top.connect("r_dur", 0, "vlA", 1)
    top.connect("r_del", 0, "vlA", 2)
    top.connect("vlA", 0, "tapA", 0)
    top.connect("vlA", 0, "dac", 0)
    top.connect("r_stop", 0, "stopmsg", 0)
    top.connect("stopmsg", 0, "vlA", 0)
    top.connect("r_blk", 0, "setmsg", 0)

    # subpatch B
    sub = Canvas(name="ovl", visible=0, x=480, y=40, w=560, h=420)
    sub.text(20, 12, f"FFT-style blocked subpatch: block~ {M} {O} {U} {D}")
    sub.obj("blk", 30, 50, f"block~ {M} {O} {U} {D}")
    sub.obj("r_envB", 30, 110, "r env")
    sub.obj("r_durB", 30, 140, "r envdur")
    sub.obj("r_delB", 30, 170, "r envdel")
    sub.obj("r_stopB", 30, 200, "r stopall")
    sub.msg("stopmsgB", 30, 230, "stop")
    sub.obj("vlB", 220, 110, "vline~")
    sub.obj("tapB", 220, 190, "tap~ 2")
    if with_outlet:
        sub.obj("outB", 220, 270, "outlet~")
    sub.connect("r_envB", 0, "vlB", 0)
    sub.connect("r_durB", 0, "vlB", 1)
    sub.connect("r_delB", 0, "vlB", 2)
    sub.connect("r_stopB", 0, "stopmsgB", 0)
    sub.connect("stopmsgB", 0, "vlB", 0)
    sub.connect("vlB", 0, "tapB", 0)
    if with_outlet:
        sub.connect("vlB", 0, "outB", 0)

    # The block~ set message box lives at top level and is connected to the
    # block object INSIDE the subpatch.  Pd allows connecting a top-level
    # message box to an object inside a subpatch?  Patch cords cannot cross
    # canvas boundaries in the file format; instead put the set receiver
    # inside the subpatch and wire it there.
    sub.obj("r_blkB", 30, 300, "r blkctl")
    sub.msg("setmsgB", 30, 330, "set \\$1 \\$2 \\$3 \\$4")
    sub.connect("r_blkB", 0, "setmsgB", 0)
    sub.connect("setmsgB", 0, "blk", 0)

    # emit: top header + top body up to the subpatch instantiation.
    # The subpatch canvas block must appear in the file at the point where
    # its `#N canvas` line is written; the `#X restore` creates the parent
    # object.  We append the subpatch fully, then the restore line in top.
    out = [top.render_header().rstrip("\n")]
    out.extend(top.lines)
    # insert subpatch canvas (its render + body + restore creates the object)
    out.append(sub.render_header().rstrip("\n"))
    out.extend(sub.lines)
    out.append(sub.render_restore(480, 300).rstrip("\n"))
    # connect top-level setmsg to nothing cross-boundary; remove the
    # top-level blk wiring (the in-subpatch receiver handles blkctl).
    with open(path, "w") as f:
        f.write("\n".join(out) + "\n")


def main():
    outdir = sys.argv[1] if len(sys.argv) > 1 else "task_verify/patches"
    os.makedirs(outdir, exist_ok=True)
    configs = [
        # name, M, O, U, D
        ("normal", 64, 1, 1, 1),     # identity-ish ordinary subpatch? kept as top-level reference only
        ("ovl256_o4", 256, 4, 1, 1),
        ("ovl512_o4", 512, 4, 1, 1),
        ("ovl1024_o4", 1024, 4, 1, 1),
        ("blk1024_o1", 1024, 1, 1, 1),
        ("up2", 1024, 1, 2, 1),
        ("down2", 1024, 1, 1, 0.5),
        ("ovl1024_o2", 1024, 2, 1, 1),
    ]
    for name, m, o, u, d in configs:
        p = os.path.join(outdir, f"cmp_{name}.pd")
        build_patch(p, m, o, u, d)
        print("wrote", p)


if __name__ == "__main__":
    main()
