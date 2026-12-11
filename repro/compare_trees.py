#!/usr/bin/env python3 -I
"""Compare two directory trees without following symlinks.

Reports differences in entry set, entry type, symlink target, and regular
file content (hashed).  Hard links are compared by (st_dev, st_ino).
Usage: compare_trees.py <dir_a> <dir_b>
"""
import hashlib
import os
import sys


def index(root):
    entries = {}
    for dirpath, dirnames, filenames in os.walk(root):
        names = dirnames + filenames
        for name in names:
            full = os.path.join(dirpath, name)
            rel = os.path.relpath(full, root)
            st = os.lstat(full)
            mode = st.st_mode
            import stat as s
            if s.S_ISLNK(mode):
                kind = "link"
                payload = os.readlink(full)
            elif s.S_ISREG(mode):
                kind = "file"
                h = hashlib.sha256()
                with open(full, "rb") as f:
                    for chunk in iter(lambda: f.read(1 << 20), b""):
                        h.update(chunk)
                payload = (h.hexdigest(), st.st_size, st.st_nlink,
                           (st.st_dev, st.st_ino))
            elif s.S_ISDIR(mode):
                kind = "dir"
                payload = None
            else:
                kind = "special"
                payload = mode
            entries[rel] = (kind, payload)
    return entries


def main():
    a, b = sys.argv[1], sys.argv[2]
    ea, eb = index(a), index(b)
    problems = []
    only_a = sorted(set(ea) - set(eb))
    only_b = sorted(set(eb) - set(ea))
    if only_a:
        problems.append(f"only in {a}: {len(only_a)} e.g. {only_a[:3]}")
    if only_b:
        problems.append(f"only in {b}: {len(only_b)} e.g. {only_b[:3]}")
    mism = 0
    for rel in sorted(set(ea) & set(eb)):
        ka, pa = ea[rel]
        kb, pb = eb[rel]
        if ka != kb:
            mism += 1
            problems.append(f"type mismatch {rel}: {ka} vs {kb}")
            continue
        if ka == "file":
            # compare content hash, size and link count; ignore inode identity
            if (pa[0], pa[1], pa[2]) != (pb[0], pb[1], pb[2]):
                mism += 1
                problems.append(f"file mismatch {rel}: {pa[:3]} vs {pb[:3]}")
        elif ka == "link" and pa != pb:
            mism += 1
            problems.append(f"symlink mismatch {rel}: {pa!r} vs {pb!r}")
    # verify hard-link grouping is preserved (same inode equivalence classes)
    def hardlink_groups(root):
        groups = {}
        for dirpath, _, filenames in os.walk(root):
            for name in filenames:
                full = os.path.join(dirpath, name)
                st = os.lstat(full)
                if st.st_nlink > 1:
                    groups.setdefault((st.st_dev, st.st_ino), set()).add(
                        os.path.relpath(full, root))
        return {frozenset(v) for v in groups.values()}

    ga = hardlink_groups(a)
    gb = hardlink_groups(b)
    if ga != gb:
        problems.append(
            f"hardlink grouping differs: {len(ga)} vs {len(gb)} groups")
    print(f"entries a={len(ea)} b={len(eb)} content-mismatches={mism} "
          f"hardlink-groups a={len(ga)} b={len(gb)}")
    if problems:
        print("FAIL")
        for p in problems[:20]:
            print(" ", p)
        sys.exit(1)
    print("OK: trees equivalent (types, symlinks, content, hardlink groups)")


if __name__ == "__main__":
    main()
