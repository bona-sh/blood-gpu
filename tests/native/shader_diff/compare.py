#!/usr/bin/env python3
"""Where naga-verdict and blood-verdict disagree.
  compare.py REFERENCE.tsv BLOOD.tsv [ACCEPTED.txt]
Prints counts per project (the part of a file name before `__`) and every disagreement. ACCEPTED lists, one regular
expression per line, reference messages that are naga's own limits and not mistakes in the shader; `#` starts a comment.
Fails when anything else differs."""
import collections, os, re, sys

BAD = {'parse', 'valid'}


def load(path):
    shaders, entries = {}, {}
    for line in open(path, errors='replace'):
        file, what, text = (line.rstrip('\n').split('\t') + ['', ''])[:3]
        if what.startswith('entry:'): entries[file, what[6:]] = text
        else: shaders[file] = (what, text)
    return shaders, entries


def main():
    (ref, ref_entries), (got, got_entries) = load(sys.argv[1]), load(sys.argv[2])
    accepted = []
    if len(sys.argv) > 3: accepted = [re.compile(l.strip()) for l in open(sys.argv[3]) if l.strip() and not l.startswith('#')]
    counts, known, wrong = collections.defaultdict(collections.Counter), 0, []
    for file, (a, a_text) in ref.items():
        b, b_text = got.get(file, ('missing', ''))
        name = os.path.basename(file)
        project = name.split('__')[0] if '__' in name else 'all'
        kind = lambda x: 'rejects' if x in BAD else x.replace('ok', 'accepts')
        counts[project][f'naga {kind(a)}, blood {kind(b)}'] += 1
        if kind(a) == kind(b): continue
        if b == 'ok' and any(r.search(a_text) for r in accepted) or a == 'ok' and any(r.search(b_text) for r in accepted): known += 1
        else: wrong.append((file, f'{a}: {a_text}', f'{b}: {b_text}'))
    for key, a in ref_entries.items():
        b = got_entries.get(key)
        if b is None: continue
        counts['entry points'][f"naga {'writes' if a == 'ok' else 'fails'}, blood {'writes' if b == 'ok' else 'fails'}"] += 1
        if a == 'ok' and b != 'ok':
            if any(r.search(b) for r in accepted): known += 1
            else: wrong.append((f'{key[0]} entry {key[1]}', a, b))
    for project in sorted(counts):
        print(f'{project:20}' + '; '.join(f'{n} {k}' for k, n in sorted(counts[project].items())))
    print(f'{len(wrong)} disagreements, and {known} known ones')
    for file, a, b in wrong: print(f'  {file}\n    naga:  {a[:500]}\n    blood: {b[:500]}')
    sys.exit(1 if wrong else 0)


main()
