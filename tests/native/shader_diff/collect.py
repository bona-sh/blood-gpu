#!/usr/bin/env python3
"""Collects the WGSL of the projects under SRC as plain files in OUT, each once.
  collect.py SRC OUT [PROJECT...]
Takes .wgsl files, the shaders written inside JavaScript, TypeScript, HTML and Python sources, and the modules of
Bevy, put together the way its preprocessor does for a few sets of definitions; `#import` and `#include` of whole files
are followed too. What another preprocessor would have to complete is counted and left out."""
import hashlib, os, random, re, sys

TEXT = {'.js': r'`([^`]*)`', '.ts': r'`([^`]*)`', '.html': r'`([^`]*)`', '.py': r'"""(.*?)"""'}
ITEM = re.compile(r'^(?:@[^\n;]*?\s|@\w+(?:\([^)]*\))?\s*)*(?:fn|struct|const|alias|override|var(?:<[^>]*>)?)\s+([A-Za-z_]\w*)', re.M)
PATH = re.compile(r'//[^\n]*|[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*')


def is_shader(text):
    return re.search(r'\bfn\s+\w+\s*\(', text) and re.search(r'@(vertex|fragment|compute|group)\b', text)


class Bevy:
    """`#import`, `#define_import_path`, `#ifdef` and `#{NAME}` of Bevy's shaders."""
    COMMON = 'VERTEX_POSITIONS VERTEX_NORMALS VERTEX_UVS VERTEX_UVS_A VERTEX_TANGENTS TONEMAP_IN_SHADER VIEW_PROJECTION_PERSPECTIVE PREPASS_FRAGMENT NORMAL_PREPASS DEPTH_PREPASS'.split()
    NUMBERS = {'MATERIAL_BIND_GROUP': 3, 'MAX_CASCADES_PER_LIGHT': 4, 'MAX_DIRECTIONAL_LIGHTS': 10, 'PER_OBJECT_BUFFER_BATCH_SIZE': 64,
               'AVAILABLE_STORAGE_BUFFER_BINDINGS': 8, 'WORLD_CACHE_SIZE': 1024}

    def __init__(self, files):
        self.files, self.modules, self.switches = files, {}, {}
        for path, text in files.items():
            m = re.search(r'^\s*#define_import_path\s+([\w:]+)', text, re.M)
            if m: self.modules[m[1]] = path
            self.switches[path] = set(re.findall(r'#(?:else )?ifn?def\s+([A-Za-z]\w*)', text))

    def lines(self, text, defs):
        """The active lines, and what they import as (name, module path)."""
        out, imports, stack, rest = [], [], [], iter(text.split('\n'))
        for line in rest:
            while line.lstrip().startswith('#import') and line.count('{') > line.count('}'): line += next(rest).split('//')[0]
            word = line.split('//')[0].split()
            head = word[0] if word else ''
            if head in ('#ifdef', '#ifndef', '#if', '#else', '#endif'):
                if head == '#endif': stack.pop(); continue
                test = True
                if head == '#else':
                    taken = stack.pop()
                    word = ['#' + word[1]] + word[2:] if len(word) > 1 else ['']
                else: taken = [False, False]
                if word[0] == '#ifdef': test = word[1] in defs
                elif word[0] == '#ifndef': test = word[1] not in defs
                elif word[0] == '#if': test = self.compare(word[1], word[2], word[3], defs)
                stack.append([test and not taken[1], taken[1] or test])
            elif all(s[0] for s in stack):
                if head == '#import': imports += self.names(line.split('#import', 1)[1].split('//')[0].strip().rstrip(';'), '')
                elif head == '#define': defs[word[1]] = word[2] if len(word) > 2 else 'true'
                elif head != '#define_import_path':
                    line = re.sub(r'#\{?(\w+)\}?', lambda m: self.value(m[1], defs), line)
                    out.append(line.replace('var<push_constant>', 'var<immediate>'))  # its name since wgpu 28
        return '\n'.join(out), imports

    def value(self, name, defs):
        given = defs.get(name, 'true')
        return given if given != 'true' else str(self.NUMBERS.get(name, 2))

    def compare(self, name, op, value, defs):
        have = defs.get(name, self.NUMBERS.get(name, 0))
        if value in ('true', 'false'): return ((name in defs) == (value == 'true')) == (op == '==')
        return {'==': int(have) == int(value), '!=': int(have) != int(value), '>=': int(have) >= int(value), '>': int(have) > int(value)}[op]

    def names(self, spec, prefix):
        m = re.match(r'^([\w:"/.]*?)(?:::)?\{(.*)\}$', spec.strip(), re.S)
        if m:
            out, depth, start, body = [], 0, 0, m[2] + ','
            for i, c in enumerate(body):
                depth += (c == '{') - (c == '}')
                if c == ',' and depth == 0:
                    if body[start:i].strip(): out += self.names(body[start:i], prefix + m[1] + '::' if m[1] else prefix)
                    start = i + 1
            return out
        path, _, alias = spec.strip().partition(' as ')
        full = prefix + path.strip()
        return [(alias.strip() or full.split('::')[-1].strip('"'), full)]

    def compose(self, path, defs):
        done, taken, out = {}, set(), []

        def add(at):
            if at in done: return done[at]
            done[at] = names = {}
            text, imports = self.lines(self.files[at], defs)
            local = {}
            for name, full in imports:
                if full in self.modules: local[name] = (add(self.modules[full]), None)
                elif '::' in full and full.rsplit('::', 1)[0] in self.modules:
                    module, item = full.rsplit('::', 1)
                    local[name] = (add(self.modules[module]), item)
                else: raise KeyError(full)
            for item in dict.fromkeys(ITEM.findall(text)):
                names[item] = item if item not in taken else f'{item}_{len(done)}'
                taken.add(names[item])

            def swap(m):
                word = m[0]
                if word.startswith('//') or text[m.start() - 1:m.start()] in ('.', '@'): return word
                if '::' in word:
                    module, item = word.rsplit('::', 1)
                    if module in local: return local[module][0].get(item, item)
                    if module in self.modules: return add(self.modules[module]).get(item, item)
                    return word
                if word in names: return names[word]
                if word in local and local[word][1]: return local[word][0].get(local[word][1], local[word][1])
                return word
            body = PATH.sub(swap, text)
            out.append(body)
            return names

        add(path)
        text = '\n'.join(out)
        enables = re.findall(r'^\s*enable [^;]*;', text, re.M)
        return '\n'.join(enables) + '\n' + re.sub(r'^\s*enable [^;]*;', '', text, flags=re.M)

    def reach(self, path):
        seen, todo = set(), [path]
        while todo:
            at = todo.pop()
            if at in seen: continue
            seen.add(at)
            for module, file in self.modules.items():
                if module in self.files[at]: todo.append(file)
                elif module.rsplit('::', 1)[0] + '::{' in self.files[at]: todo.append(file)
        return sorted(set().union(*(self.switches[s] for s in seen)))

    def variants(self, path):
        rng, switches = random.Random(path), self.reach(path)
        yield {}
        yield {d: 'true' for d in self.COMMON}
        for _ in range(14):
            share = rng.choice((0.15, 0.3, 0.5))
            yield {d: 'true' for d in switches if rng.random() < share or (d in self.COMMON and rng.random() < 0.7)}


INCLUDE = re.compile(r'^\s*#(?:import|include)\s+[<"]?([\w./-]+)[>"]?\s*$')


def include(files, path, defs, seen):
    """The text with the files it names, each once, and one side of every `#ifdef`; None when something is missing."""
    out, active = [], []
    for line in files[path].split('\n'):
        word = line.split('//')[0].split()
        head = word[0] if word else ''
        if head in ('#ifdef', '#ifndef'): active.append((word[1] in defs) == (head == '#ifdef'))
        elif head == '#else': active[-1] = not active[-1]
        elif head == '#endif': active.pop()
        elif all(active):
            m = INCLUDE.match(line)
            if m:
                near = os.path.normpath(os.path.join(os.path.dirname(path), m[1]))
                found = [f for f in files if f == near or os.path.basename(f) == m[1] + '.wgsl']
                if not found: return None
                if found[0] in seen: continue
                seen.add(found[0])
                line = include(files, found[0], defs, seen)
                if line is None: return None
            elif head.startswith('#'): return None
            out.append(line)
    return '\n'.join(out)


def main():
    source, out = sys.argv[1:3]
    os.makedirs(out, exist_ok=True)
    seen, left_out = set(), {}

    def put(project, name, text):
        key = hashlib.sha256(text.encode()).hexdigest()
        if key in seen: return
        seen.add(key)
        with open(os.path.join(out, project + '__' + re.sub(r'[^\w.-]', '_', name) + '.wgsl'), 'w') as f: f.write(text)

    for project in sorted(sys.argv[3:] or os.listdir(source)):
        root, modules, parts = os.path.join(source, project), {}, {}
        for folder, dirs, files in os.walk(root):
            dirs[:] = sorted(d for d in dirs if d != '.git')
            for file in sorted(files):
                path = os.path.join(folder, file)
                ext, name = os.path.splitext(file)[1], os.path.relpath(path, root)
                if ext != '.wgsl' and ext not in TEXT: continue
                try: text = open(path, encoding='utf-8').read()
                except UnicodeDecodeError: continue
                if ext == '.wgsl':
                    parts[name] = text
                    if project == 'bevy': modules[name] = text
                    elif re.search(r'^\s*#(import|include|ifn?def)\b', text, re.M): modules[name] = text
                    elif re.search(r'^\s*#\w|\{\{|\$\{', text, re.M): left_out[project] = left_out.get(project, 0) + 1
                    else: put(project, name, text)
                    continue
                for i, shader in enumerate(re.findall(TEXT[ext], text, re.S)):
                    if not is_shader(shader): continue
                    if re.search(r'\$\{|\{\{|^\s*#\w', shader, re.M): left_out[project] = left_out.get(project, 0) + 1
                    else: put(project, f'{name}.{i}', shader)
        if modules and project != 'bevy':
            for name, text in modules.items():
                if not re.search(r'@(vertex|fragment|compute)', text): continue
                switches = sorted(set(re.findall(r'^\s*#ifn?def\s+(\w+)', text, re.M)))
                for i, defs in enumerate([[]] + [[s] for s in switches]):
                    whole = include(parts, name, defs, {name})
                    if whole is None or '{{' in whole: left_out[project] = left_out.get(project, 0) + 1
                    else: put(project, f'{name}.{i}', whole)
        elif modules:
            bevy = Bevy(modules)
            for name, text in modules.items():
                if not re.search(r'@(vertex|fragment|compute)', text): continue
                for i, defs in enumerate(bevy.variants(name)):
                    try: put(project, f'{name}.{i}', bevy.compose(name, defs))
                    except (KeyError, IndexError): left_out[project] = left_out.get(project, 0) + 1
    for project, n in left_out.items(): print(f'{project}: {n} shaders left out, they need another preprocessor')
    print(f'{len(seen)} shaders')


main()
