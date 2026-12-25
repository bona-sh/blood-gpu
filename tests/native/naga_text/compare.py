#!/usr/bin/env python3
"""Compare the MSL of two directories written by pkg/naga_text and by the naga 29 reference program.

compare.py REFERENCE OURS [LIST] [--show N]

Two texts count as the same if they differ in nothing but the language version line and what is different on purpose:
how loops are kept from being assumed finite (ModuleWriter.put_loop), the fence at the start (put_entry_point) and the
hidden zero in the numerators of divisions (put_binary).
"""
import collections
import os
import re
import sys

OURS = re.compile(
    r"^ *(uint2 loop_bound\w* = uint2\(\w+\);"
    r"|if \(metal::all\(loop_bound\w* == uint2\(0u\)\)\) \{ break; \}\n *loop_bound\w* -= .*"
    r"|const uint loop_limit\w* = ~metal::simd_or\(0u\);"
    r"|const uint zero\w* = metal::simd_or\(0u\);"
    r"|metal::atomic_thread_fence\(metal::mem_flags::mem_device, metal::memory_order_relaxed\);"
    r"|if \(loop_limit\w* == 0u\) \{ break; \})\n",
    re.M,
)


def entries(path):
    """{(stage, name): text}, or {None: error} for a shader that is refused as a whole."""
    text = open(path, encoding="utf-8", errors="replace").read()
    if text.startswith("//ERR") or not text.startswith("//EP"):
        return {None: text.split("\n", 1)[0]}
    out = {}
    for part in re.split(r"^//EP ", text, flags=re.M)[1:]:
        head, body = part.split("\n", 1)
        if not body.startswith("//ERR"):
            body = re.sub(r"^// language: metal.*\n", "", body, count=1, flags=re.M)
            if "metal::simd_or(0u);" in body:
                body = re.sub(r" \^ zero\w*(?=, )", "", body)
            body = OURS.sub("", body)
        out[tuple(head.split(" ", 1))] = body
    return out


def main():
    args = sys.argv[1:]
    show = 0
    if "--show" in args:
        at = args.index("--show")
        show = int(args[at + 1])
        del args[at:at + 2]
    reference, ours = args[:2]
    names = open(args[2]).read().split("\n") if len(args) > 2 else None
    count = collections.Counter()
    refused = collections.defaultdict(list)
    accepted = collections.defaultdict(list)
    different = collections.defaultdict(list)
    for f in sorted(os.listdir(ours), key=lambda f: int(f.split(".")[0])):
        k = int(f.split(".")[0])
        label = "%d %s" % (k, names[k] if names else "")
        a, b = entries(os.path.join(reference, f)), entries(os.path.join(ours, f))
        if None in a:
            if None in b or not b:
                count["shaders refused by both"] += 1
            else:
                count["shaders only naga refuses"] += 1
                accepted[re.sub(r"`.*?`|\d+", "_", a[None])[:90]].append(label)
            continue
        for key, want in a.items():
            got = b.get(key, b.get(None, "//ERR missing"))
            if want.startswith("//ERR"):
                count["entry points naga does not write"] += 1
                if not got.startswith("//ERR"):
                    accepted[want.split("\n")[0][:90]].append(label + " " + key[1])
                continue
            count["entry points"] += 1
            if got.startswith("//ERR"):
                count["refused"] += 1
                refused[re.sub(r"`.*?`|\d+", "_", got.split("\n")[0])[:120]].append(label + " " + key[1])
            elif got == want:
                count["same"] += 1
            else:
                count["different"] += 1
                w, g = want.split("\n"), got.split("\n")
                i = next((i for i in range(min(len(w), len(g))) if w[i] != g[i]), min(len(w), len(g)) - 1)
                kind = re.sub(r"\w*\d\w*", "_", w[i])[:60] + " | " + re.sub(r"\w*\d\w*", "_", g[i])[:60]
                different[kind].append((label + " " + key[1], w[i], g[i]))
    for k, v in count.items():
        print("%-34s %d" % (k, v))
    if count["entry points"]:
        print("same: %.2f%%" % (100 * count["same"] / count["entry points"]))
    for title, groups in (("refused", refused), ("only refused by naga", accepted)):
        print("\n== %s" % title)
        for k, v in sorted(groups.items(), key=lambda kv: -len(kv[1]))[:40]:
            print("%6d  %s   e.g. %s" % (len(v), k, v[0]))
    print("\n== different")
    for k, v in sorted(different.items(), key=lambda kv: -len(kv[1]))[: show or 25]:
        print("%6d  %s\n        naga: %s\n        ours: %s" % (len(v), v[0][0], v[0][1].strip()[:200], v[0][2].strip()[:200]))


main()
