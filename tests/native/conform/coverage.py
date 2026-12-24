#!/usr/bin/env python3
"""Lists every function the library exports with the conformance checks that call it, from the compiled checks.

    tests/native/conform/coverage.py [--all]

Prints the first checks of each function, all of them with --all. Exits 1 when a function is not called by any check."""
import pathlib, re, subprocess, sys

here = pathlib.Path(__file__).resolve().parent
root = here.parents[2]
exported = [s[1:] for s in (root / "pkg/wgpu_native/csrc/exported_symbols.txt").read_text().split()]

calls = {}    # function -> functions it calls or refers to
checks = {}   # check -> function
for src in sorted(here.glob("*.c")) + [here.parent / "common/bt.c"]:
    asm = subprocess.run(["cc", "-std=c11", "-O0", "-S", "-I", root / "pkg/wgpu_native/include", src, "-o", "-"], check=True, capture_output=True, text=True).stdout
    # Static functions of different files may share a name.
    label = re.compile(r"^_(\w+):", re.M)
    local = {f for f in label.findall(asm) if not f.startswith(("cf_", "bt_"))}
    here_name = lambda f: f"{src.stem}.{f}" if f in local else f
    now = set()
    for line in asm.splitlines():
        if m := label.match(line):
            now = calls.setdefault(here_name(m[1]), set())
        elif line.startswith("\t") and not line.startswith("\t."):
            now.update(here_name(f) for f in re.findall(r"\b_(\w+)", line))
    code = src.read_text()
    if table := re.search(r"CfCheck CHECKS\[\] = \{(.*?)\};", code, re.S):
        for name, fn in re.findall(r'\{"([\w-]+)", (\w+),', table[1]) + re.findall(r'\bL\("([\w-]+)", (\w+)\)', table[1]):
            checks[f"{src.stem[3:]}/{name}"] = here_name(fn)

def reach(fn):
    """Exported functions `fn` calls, with the length of the way there."""
    seen, todo, out = {fn}, [(fn, 0)], {}
    for f, depth in todo:
        for c in calls.get(f, ()):
            if c in exported_set:
                out.setdefault(c, depth)
            elif c not in seen:
                seen.add(c)
                todo.append((c, depth + 1))
    return out

exported_set = set(exported)
users = {f: [] for f in exported}
for check, fn in checks.items():
    for f, depth in reach(fn).items():
        users[f].append((depth, check))
driver = reach("cf.open_all") | reach("cf.child")
missing = 0
for f in exported:
    found = [c for _, c in sorted(users[f])]
    if not found and f in driver:
        found = ["(every run)"]
    missing += not found
    shown = found if "--all" in sys.argv else found[:3]
    print(f"{f}: {', '.join(shown) or 'NOT TESTED'}" + (f" and {len(found) - len(shown)} more" if len(found) > len(shown) else ""))
print(f"{len(exported)} functions, {missing} not tested", file=sys.stderr)
sys.exit(missing > 0)
