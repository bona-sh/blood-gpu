#!/usr/bin/env python3
"""Runs cases of the WebGPU conformance suite on two builds of libwgpu_native.dylib and lists what only the reference passes.

  tests/native/run_cts.py CTS REF_LIB TEST_LIB OUT CASES [SECONDS [WORKERS]]

CTS is the program of webgpu-native-cts, the C++ port of the suite (it is not part of this repository), built with
  cmake -DCTS_BACKEND=wgpu-native -DCTS_WGPU_NATIVE_DIR=<include/ and lib/ of wgpu-native> -DCMAKE_BUILD_TYPE=Release
CASES is a file with one case per line, as `CTS --list-cases 'webgpu:api,*'` prints them.
Each library gets half of SECONDS (default 240). Every case ends up in OUT/ref.tsv and OUT/test.tsv, also when the
library aborts or hangs; run again with the same OUT to go on where the last run stopped.
Exits 0 when the reference passes nothing that the library under test does not, 1 otherwise, 2 while cases are left.
"""
import collections, os, select, subprocess, sys, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
SILENT = 25  # seconds without a result before a case counts as hanging


def load(path):
    """case -> (pass | skip | fail | crash, first message)"""
    out = {}
    if os.path.exists(path):
        for line in open(path, errors="replace"):
            case, kind, text = line.rstrip("\n").split("\t", 2)
            out[case] = (kind, text)
    return out


def run(cts, lib, out, cases, seconds, workers):
    end = time.time() + seconds
    have = load(out)
    groups = collections.OrderedDict()
    for case in cases:
        if case not in have:
            groups.setdefault(case.split(":")[1], []).append(case)
    jobs = []
    for g in groups.values():
        for i in range(0, len(g), 200):
            if jobs and len(jobs[-1]) + len(g[i:i + 200]) <= 200:
                jobs[-1] += g[i:i + 200]
            else:
                jobs.append(g[i:i + 200])
    lock, env = threading.Lock(), dict(os.environ, DYLD_LIBRARY_PATH=lib)

    def put(case, kind, text):
        with lock, open(out, "a") as f:
            f.write(f"{case}\t{kind}\t{' '.join(text.split())[:500]}\n")

    def one_process(left, errors):
        """Runs `left` until the process ends; returns the cases without a result."""
        errors.seek(0), errors.truncate()
        p = subprocess.Popen([cts, *left, "--shard", "0/1", "--shard-results"], stdout=subprocess.PIPE, stderr=errors, env=env)
        wanted, results, current = set(left), collections.defaultdict(list), None
        rest, last, hung = b"", time.time(), False

        def finish(case):
            if case not in wanted:
                return
            wanted.discard(case)
            bad = [m for s, m in results[case] if s not in ("pass", "skip")]
            kind = "fail" if bad else "pass" if any(s == "pass" for s, _ in results[case]) else "skip"
            put(case, kind, bad[0] if bad else "")

        while time.time() < end and not hung:
            if select.select([p.stdout], [], [], 0.5)[0]:
                data = os.read(p.stdout.fileno(), 65536)
                if not data:
                    break
                last = time.time()
                *lines, rest = (rest + data).split(b"\n")
                for line in lines:
                    field = line.decode("utf-8", "replace").split("\t")
                    if field[0] != "RESULT" or len(field) < 3:
                        continue
                    if field[2] != current:
                        if current:
                            finish(current)
                        current = field[2]
                    results[current].append((field[1], field[3] if len(field) > 3 else ""))
            hung = time.time() - last > SILENT
        else:
            p.kill()
        code = p.wait()
        if not hung and time.time() >= end:
            return [c for c in left if c in wanted]
        # The suite prints the results of a case together, once it is over: what ended the process is the next one.
        if current:
            finish(current)
        left = [c for c in left if c in wanted]
        # After a lost device the suite ends with a positive code to be started again.
        if left and (hung or code <= 0 or not results):
            errors.seek(0)
            text = errors.read()
            put(left.pop(0), "crash", "hangs" if hung else f"exit {code} " + text[max(text.find("panicked"), 0):][:400])
        return left

    def work(n):
        with open(f"{out}.stderr{n}", "w+", errors="replace") as errors:
            while time.time() < end:
                with lock:
                    if not jobs:
                        return
                    left = jobs.pop(0)
                while left and time.time() < end:
                    left = one_process(left, errors)

    threads = [threading.Thread(target=work, args=(n,)) for n in range(workers)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()


def main():
    if len(sys.argv) < 6:
        sys.exit(__doc__)
    cts, ref_lib, test_lib, out, cases = (os.path.abspath(a) for a in sys.argv[1:6])
    seconds = float(sys.argv[6]) if len(sys.argv) > 6 else 240
    workers = int(sys.argv[7]) if len(sys.argv) > 7 else 2
    cases = [c.strip() for c in open(cases) if c.strip()]
    os.makedirs(out, exist_ok=True)
    for name, lib in (("test", test_lib), ("ref", ref_lib)):
        run(cts, lib, f"{out}/{name}.tsv", cases, seconds / 2, workers)
    ref, test = load(f"{out}/ref.tsv"), load(f"{out}/test.tsv")
    both = [c for c in cases if c in ref and c in test]
    print(f"{len(both)} of {len(cases)} cases ran on both")
    for (r, t), n in sorted(collections.Counter((ref[c][0], test[c][0]) for c in both).items()):
        print(f"  reference {r:5}  test {t:5}  {n}")
    accepted = dict(line.rstrip("\n").split(" | ", 1) for line in open(f"{HERE}/cts_accepted.txt") if " | " in line and line[0] != "#")
    worse = [c for c in both if ref[c][0] == "pass" and test[c][0] != "pass"]
    bad = 0
    for c in worse:
        why = next((w for prefix, w in accepted.items() if c.startswith(prefix)), None)
        bad += why is None
        print(f"{'accepted' if why else 'WORSE'}  {c}\n    {why or test[c][0] + ': ' + test[c][1]}")
    sys.exit(1 if bad else 2 if len(both) < len(cases) else 0)


if __name__ == "__main__":
    main()
