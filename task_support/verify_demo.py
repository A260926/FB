#!/usr/bin/env python3
"""verify_demo.py — independent, output-only checker for attribution_demo.

It never links against the C++ library: it reads attribution_table.json and
the generated PLY/OBJ artifacts and verifies the hand-computed groove case
and the color encoding.  A rendering tool that only looks at the PLY colors
can perform the same checks.

Usage: python3 task_support/verify_demo.py [output_dir]
Exit code 0 when every check passes.
"""

import json
import math
import os
import sys


class Checker:
    def __init__(self):
        self.checks = 0
        self.failures = 0

    def check(self, cond, msg):
        self.checks += 1
        if cond:
            print(f"  [PASS] {msg}")
        else:
            self.failures += 1
            print(f"  [FAIL] {msg}")


def parse_ascii_ply(path):
    """Parse the small ASCII PLY files written by attribution_demo.cpp."""
    with open(path, "r", encoding="ascii") as f:
        lines = f.readlines()

    if not lines or lines[0].strip() != "ply":
        raise ValueError(f"{path}: not a PLY file")

    idx = 0
    header = []
    while idx < len(lines):
        line = lines[idx].strip()
        idx += 1
        header.append(line)
        if line == "end_header":
            break

    n_vertices = 0
    n_faces = 0
    face_props = []
    in_face = False
    for h in header:
        parts = h.split()
        if parts[0] == "element":
            if parts[1] == "vertex":
                n_vertices = int(parts[2])
                in_face = False
            elif parts[1] == "face":
                n_faces = int(parts[2])
                in_face = True
        elif parts[0] == "property" and in_face:
            face_props.append(parts)

    vertices = []
    for _ in range(n_vertices):
        vals = lines[idx].split()
        idx += 1
        vertices.append(tuple(float(v) for v in vals[:3]))

    faces = []
    for _ in range(n_faces):
        vals = lines[idx].split()
        idx += 1
        n = int(vals[0])
        inds = [int(v) for v in vals[1:1 + n]]
        rest = vals[1 + n:]
        rgb = None
        # The demo writes uchar red/green/blue immediately after indices.
        if len(rest) >= 3:
            rgb = tuple(int(v) for v in rest[:3])
        faces.append({"idx": inds, "rgb": rgb})

    return vertices, faces


def triangle_area3(a, b, c):
    ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
    vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
    cx = uy * vz - uz * vy
    cy = uz * vx - ux * vz
    cz = ux * vy - uy * vx
    return 0.5 * math.sqrt(cx * cx + cy * cy + cz * cz)


def face_area(face, vertices):
    inds = face["idx"]
    if len(inds) < 3:
        return 0.0
    total = 0.0
    for k in range(1, len(inds) - 1):
        total += triangle_area3(vertices[inds[0]],
                                vertices[inds[k]],
                                vertices[inds[k + 1]])
    return total


def main():
    out_dir = sys.argv[1] if len(sys.argv) > 1 else "attribution_output"
    c = Checker()
    print(f"Verifying demo artifacts in {out_dir}")

    json_path = os.path.join(out_dir, "attribution_table.json")
    c.check(os.path.isfile(json_path), "attribution_table.json exists")
    with open(json_path, "r", encoding="utf-8") as f:
        table = json.load(f)

    c.check(table["handCheck"]["passed"] is True, "C++ hand-check verdict is PASS")
    c.check(all(line.startswith("PASS") for line in table["handCheck"]["checks"]),
            f"all recorded C++ check lines PASS ({len(table['handCheck']['checks'])} lines)")

    palette = {p["hull"]: tuple(p["rgb"]) for p in table["palette"]}
    red = palette[0]
    blue = palette[1]
    gray = (110, 110, 110)
    magenta = (255, 0, 255)

    sp_i = table["scene"]["spanningProbeIndex"]
    ed_i = table["scene"]["edgeProbeIndex"]
    dg_i = table["scene"]["degenerateProbeIndex"]
    c.check((sp_i, ed_i, dg_i) == (24, 25, 26), "probe triangle indices are 24/25/26 in input order")

    ideal = {t["index"]: t for t in table["idealReference"]["triangles"]}
    real = {t["index"]: t for t in table["vhacdReal"]["report"]["triangles"]}
    c.check(len(ideal) == 27 and len(real) == 27, "reports contain all 27 input triangles in order")
    c.check(table["idealReference"]["hullCount"] == 2 and table["vhacdReal"]["snapshotHullCount"] == 2,
            "both runs number two hulls")

    # --- Hand numbers from the ideal reference table -----------------------
    sp = ideal[sp_i]
    ov = {o["hull"]: o for o in sp["overlaps"]}
    c.check(sp["conflict"] and len(sp["overlaps"]) == 2 and sp["primaryHull"] == 1,
            "ideal spanning probe: conflict, two overlaps, primary hull 1")
    c.check(0 in ov and 1 in ov, "ideal spanning probe reports hull 0 and hull 1")
    if 0 in ov and 1 in ov:
        c.check(abs(ov[0]["area"] - 1.4) < 1e-6, f"ideal spanning hull0 area 1.4 (got {ov[0]['area']:.10f})")
        c.check(abs(ov[1]["area"] - 1.8) < 1e-6, f"ideal spanning hull1 area 1.8 (got {ov[1]['area']:.10f})")
        c.check(abs(ov[0]["ratio"] - 0.4375) < 1e-10, "ideal spanning hull0 ratio 7/16")
        c.check(abs(ov[1]["ratio"] - 0.5625) < 1e-10, "ideal spanning hull1 ratio 9/16")
        c.check(abs(ov[0]["area"] + ov[1]["area"] - 3.2) < 1e-6, "the two pieces sum to the 3.2 source area")

    ed = ideal[ed_i]
    c.check(ed["unattributed"] and ed["overlaps"] == [],
            "ideal edge-only probe is unattributed with no positive overlap")
    c.check(bool(ed["contacts"]) and ed["contacts"][0]["hull"] == 1 and
            ed["contacts"][0]["kind"] == "edge",
            "ideal edge-only probe records an edge contact with hull 1")

    dg = ideal[dg_i]
    c.check(dg["degenerate"] and dg["primaryHull"] is None and dg["overlaps"] == [],
            "ideal degenerate probe flagged independently with no primary")

    # --- Long-format CSV reverse table (must agree with the real JSON) ------
    csv_path = os.path.join(out_dir, "attribution_table.csv")
    c.check(os.path.isfile(csv_path), "attribution_table.csv exists")
    if os.path.isfile(csv_path):
        import csv as csv_mod
        with open(csv_path, "r", encoding="ascii", newline="") as f:
            rows = list(csv_mod.DictReader(f))
        by_tri = {}
        for row in rows:
            by_tri.setdefault(int(row["triangle_index"]), []).append(row)
        c.check(set(by_tri.keys()) == set(range(27)), "CSV covers every input triangle index 0..26")
        consistent = True
        detail = ""
        for i, t in real.items():
            cr = by_tri.get(i, [])
            if t["overlaps"]:
                csv_map = {int(r["hull_id"]): float(r["overlap_ratio"])
                           for r in cr if r["hull_id"] != ""}
                json_map = {o["hull"]: o["ratio"] for o in t["overlaps"]}
                if set(csv_map) != set(json_map) or any(
                        abs(csv_map[h] - json_map[h]) > 1e-8 for h in json_map):
                    consistent = False
                    detail = f"tri {i}: csv={csv_map} json={json_map}"
                    break
            else:
                if len(cr) != 1 or cr[0]["hull_id"] != "":
                    consistent = False
                    detail = f"tri {i}: expected single status row, got {cr}"
                    break
        c.check(consistent, f"CSV long table is consistent with the JSON real report {detail}")
        sp_rows = by_tri.get(sp_i, [])
        sp_hulls = {r["hull_id"] for r in sp_rows if r["hull_id"] != ""}
        c.check(sp_hulls == {"0", "1"} and any(r["conflict"] == "true" for r in sp_rows),
                f"CSV spanning triangle {sp_i} has hull 0/1 overlap rows with conflict ({sp_hulls})")
        dg_rows = by_tri.get(dg_i, [])
        c.check(len(dg_rows) == 1 and dg_rows[0]["status"] == "degenerate" and dg_rows[0]["hull_id"] == "",
                "CSV degenerate triangle is a single status row with no hull")

    # --- Color-only evidence: exact spanning split PLY ---------------------
    split_path = os.path.join(out_dir, "handcheck_spanning_split.ply")
    c.check(os.path.isfile(split_path), "handcheck_spanning_split.ply exists")
    if os.path.isfile(split_path):
        verts, faces = parse_ascii_ply(split_path)
        area_by_color = {}
        count_by_color = {}
        for fc in faces:
            a = face_area(fc, verts)
            key = fc["rgb"]
            area_by_color[key] = area_by_color.get(key, 0.0) + a
            count_by_color[key] = count_by_color.get(key, 0) + 1
        c.check(set(area_by_color.keys()) == {red, blue},
                f"split PLY uses exactly hull colors red {red} and blue {blue} (got {list(area_by_color)})")
        if red in area_by_color and blue in area_by_color:
            c.check(abs(area_by_color[red] - 1.4) < 1e-4,
                    f"red fragments total hand area 1.4 (got {area_by_color[red]:.6f})")
            c.check(abs(area_by_color[blue] - 1.8) < 1e-4,
                    f"blue fragments total hand area 1.8 (got {area_by_color[blue]:.6f})")
            c.check(count_by_color[red] == 2 and count_by_color[blue] == 1,
                    f"red quad fans into 2 faces, blue triangle 1 face (got {count_by_color})")
        print(f"         color areas: { {k: round(v, 6) for k, v in area_by_color.items()} }")

    # --- Color-only evidence: ideal source primary PLY --------------------
    src_path = os.path.join(out_dir, "handcheck_source_primary.ply")
    c.check(os.path.isfile(src_path), "handcheck_source_primary.ply exists")
    if os.path.isfile(src_path):
        verts, faces = parse_ascii_ply(src_path)
        c.check(len(faces) == 27, f"source PLY has 27 faces in input order (got {len(faces)})")
        if len(faces) == 27:
            c.check(faces[sp_i]["rgb"] == blue, f"spanning face color = primary hull blue {blue} (got {faces[sp_i]['rgb']})")
            c.check(faces[ed_i]["rgb"] == gray, f"edge face color = unattributed gray {gray} (got {faces[ed_i]['rgb']})")
            c.check(faces[dg_i]["rgb"] == magenta, f"degenerate face color = magenta {magenta} (got {faces[dg_i]['rgb']})")
            c.check(faces[0]["rgb"] == red and faces[12]["rgb"] == blue,
                    "first prism-A face red (hull0), first prism-B face blue (hull1)")

    # --- Real run PLY colors must agree with the JSON table ----------------
    real_src_path = os.path.join(out_dir, "groove_attribution.ply")
    c.check(os.path.isfile(real_src_path), "groove_attribution.ply exists")
    if os.path.isfile(real_src_path):
        verts, faces = parse_ascii_ply(real_src_path)
        c.check(len(faces) == 27, "real source PLY has 27 faces")
        mismatches = []
        for i, t in real.items():
            if t["degenerate"]:
                expected = magenta
            elif t["unattributed"] or t["primaryHull"] is None:
                expected = gray
            else:
                expected = palette[t["primaryHull"]]
            if i < len(faces) and faces[i]["rgb"] != expected:
                mismatches.append((i, faces[i]["rgb"], expected))
        c.check(not mismatches, f"every real PLY face color matches its JSON primary attribution (mismatches={mismatches[:5]})")
        rsp = real[sp_i]
        c.check(rsp["conflict"] and len(rsp["overlaps"]) >= 2,
                f"real V-HACD spanning probe is conflict with {len(rsp['overlaps'])} overlaps")
        c.check(real[dg_i]["degenerate"], "real run keeps degenerate probe flagged")

    frag_path = os.path.join(out_dir, "groove_fragments.ply")
    c.check(os.path.isfile(frag_path), "groove_fragments.ply exists")
    if os.path.isfile(frag_path):
        verts, faces = parse_ascii_ply(frag_path)
        c.check(len(faces) > 0, f"real fragment PLY contains {len(faces)} colored fragment faces")
        allowed = set(palette.values())
        bad = [f["rgb"] for f in faces if f["rgb"] not in allowed]
        c.check(not bad, "all real fragment colors come from the hull palette")

    # --- Colored OBJ of the real hull blocks -------------------------------
    obj_path = os.path.join(out_dir, "groove_hulls.obj")
    mtl_path = os.path.join(out_dir, "groove_hulls.mtl")
    c.check(os.path.isfile(obj_path) and os.path.isfile(mtl_path), "groove_hulls.obj + .mtl exist")
    if os.path.isfile(obj_path):
        obj_text = open(obj_path, encoding="ascii").read()
        c.check("o hull_0" in obj_text and "o hull_1" in obj_text, "OBJ contains hull_0 and hull_1 groups")
        c.check("usemtl hull_0" in obj_text and "usemtl hull_1" in obj_text, "OBJ references per-hull materials")
        n_obj_faces = sum(1 for ln in obj_text.splitlines() if ln.startswith("f "))
        c.check(n_obj_faces > 0, f"OBJ contains {n_obj_faces} hull triangles (original V-HACD geometry)")
    if os.path.isfile(mtl_path):
        mtl_text = open(mtl_path, encoding="ascii").read()
        c.check("newmtl hull_0" in mtl_text and "newmtl hull_1" in mtl_text, "MTL defines hull_0/hull_1 materials")
        c.check("Kd 0.870588 0.250980 0.250980" in mtl_text or "Kd 0.87" in mtl_text,
                "MTL hull_0 diffuse color matches palette red")

    print(f"\nverify_demo: {c.checks} checks, {c.failures} failures")
    if c.failures == 0:
        print("OUTPUT VERIFICATION PASSED")
        return 0
    print("OUTPUT VERIFICATION FAILED")
    return 1


if __name__ == "__main__":
    sys.exit(main())
