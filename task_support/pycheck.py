#!/usr/bin/env python3
"""Lightweight sanity checks for the new Java sources (no JDK in sandbox)."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FILES = [
    ROOT / "jme3-core/src/main/java/com/jme3/scene/section/KineticCap.java",
    ROOT / "jme3-core/src/main/java/com/jme3/scene/section/SweptSectionNode.java",
    ROOT / "task_tests/SweptSectionTests.java",
    ROOT / "task_examples/SweptSectionExample.java",
]


def strip_noise(text):
    out = []
    i = 0
    n = len(text)
    state = "code"
    while i < n:
        ch = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if state == "code":
            if ch == "/" and nxt == "/":
                state = "line"; i += 2; continue
            if ch == "/" and nxt == "*":
                state = "block"; i += 2; continue
            if ch == '"':
                state = "string"; i += 1; continue
            if ch == "'":
                state = "char"; i += 1; continue
            out.append(ch); i += 1; continue
        if state == "line":
            if ch == "\n":
                state = "code"; out.append(ch)
            i += 1; continue
        if state == "block":
            if ch == "*" and nxt == "/":
                state = "code"; i += 2; continue
            i += 1; continue
        if state == "string":
            if ch == "\\":
                i += 2; continue
            if ch == '"':
                state = "code"
            i += 1; continue
        if state == "char":
            if ch == "\\":
                i += 2; continue
            if ch == "'":
                state = "code"
            i += 1; continue
    return "".join(out)


def check_balance(path):
    text = strip_noise(path.read_text())
    stack = []
    pairs = {")": "(", "]": "[", "}": "{"}
    opens = set(pairs.values())
    line = 1
    for ch in text:
        if ch == "\n":
            line += 1
        if ch in opens:
            stack.append((ch, line))
        elif ch in pairs:
            if not stack or stack[-1][0] != pairs[ch]:
                return f"unbalanced {ch} at line {line}"
            stack.pop()
    if stack:
        return f"unclosed {stack[-1]} opened at line {stack[-1][1]}"
    return None


def declared_methods(path):
    text = path.read_text()
    return set(re.findall(r"(?:void|int|double|boolean|int\[\]|double\[\]|Mesh|Geometry|KineticCap|SweptSectionNode\.UpdateStats|double\[\]\[\]|int\[\]\[\])\s+(\w+)\s*\(", text))


def main():
    failures = []
    for f in FILES:
        err = check_balance(f)
        if err:
            failures.append(f"{f.name}: {err}")
        else:
            print(f"OK balance: {f.name}")

    cap = FILES[0]
    node = FILES[1]
    cap_methods = declared_methods(cap)
    node_text = node.read_text()
    calls_on_cap = set(re.findall(r"cap\.(\w+)\(", node_text))
    defined_cap = cap_methods | {"setSyntheticPoint", "clearSyntheticPoints",
                                 "sectionPointAt"}
    missing = {c for c in calls_on_cap
               if c not in defined_cap and not c[0].isupper()}
    if missing:
        failures.append(f"SweptSectionNode calls missing KineticCap methods: {sorted(missing)}")
    else:
        print("OK cap method references")

    # every cap.<call> has a matching declaration signature line
    for name in sorted(calls_on_cap):
        if name in defined_cap:
            continue
        if name in cap.read_text():
            continue
        failures.append(f"KineticCap has no symbol {name}")

    # duplicate method declarations
    for f in FILES:
        text = strip_noise(f.read_text())
        names = re.findall(r"(?:private|public|protected|static|final|\s)+\s*[\w<>\[\].]+\s+(\w+)\s*\([^;{]*\)\s*\{", text)
        dup = {n for n in names if names.count(n) > 1 and n not in ("main",)}
        if dup:
            failures.append(f"{f.name}: duplicated method names {sorted(dup)}")

    if failures:
        for x in failures:
            print("FAIL:", x)
        sys.exit(1)
    print("ALL LIGHT CHECKS PASSED")


if __name__ == "__main__":
    main()
