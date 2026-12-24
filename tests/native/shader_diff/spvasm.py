#!/usr/bin/env python3
"""Assembles SPIR-V text, for the test shaders of public projects that only have that.
  spvasm.py AUTOGEN OUT FILE...
AUTOGEN is autogen_spirv.rs of the Rust crate `spirv`, where the numbers of the names come from. Knows as much of the
language as disassemblers write. Prints the path of every module written to OUT."""
import os, re, struct, sys

TOKEN = re.compile(r'"(?:[^"\\]|\\.)*"|;[^\n]*|[^\s"]+')
# Kinds of the operands after type and result; the last one repeats. Others are ids, numbers or strings.
KINDS = {
    'Capability': ['Capability'], 'MemoryModel': ['AddressingModel', 'MemoryModel'], 'Source': ['SourceLanguage'],
    'EntryPoint': ['ExecutionModel', ''], 'ExecutionMode': ['', 'ExecutionMode'], 'ExecutionModeId': ['', 'ExecutionMode'],
    'TypePointer': ['StorageClass', ''], 'TypeForwardPointer': ['', 'StorageClass'], 'Variable': ['StorageClass', ''],
    'Function': ['FunctionControl', ''], 'TypeImage': ['', 'Dim', '', '', '', '', 'ImageFormat', 'AccessQualifier'],
    'Decorate': ['', 'Decoration', '?'], 'MemberDecorate': ['', '', 'Decoration', '?'], 'DecorateId': ['', 'Decoration', ''],
    'Load': ['', 'MemoryAccess', ''], 'Store': ['', '', 'MemoryAccess', ''], 'CopyMemory': ['', '', 'MemoryAccess', ''],
    'LoopMerge': ['', '', 'LoopControl', ''], 'SelectionMerge': ['', 'SelectionControl'], 'SpecConstantOp': ['Op', ''],
}
for op, at in {'SampleImplicitLod': 2, 'SampleExplicitLod': 2, 'SampleDrefImplicitLod': 3, 'SampleDrefExplicitLod': 3,
               'SampleProjImplicitLod': 2, 'SampleProjExplicitLod': 2, 'SampleProjDrefImplicitLod': 3,
               'SampleProjDrefExplicitLod': 3, 'Fetch': 2, 'Gather': 3, 'DrefGather': 3, 'Read': 2, 'Write': 3}.items():
    KINDS['Image' + op] = [''] * at + ['ImageOperands', '']
for op in 'IAdd FAdd SMin UMin FMin SMax UMax FMax BitwiseAnd BitwiseOr BitwiseXor LogicalAnd LogicalOr LogicalXor'.split():
    KINDS['GroupNonUniform' + op] = ['', 'GroupOperation', '']
KINDS['GroupNonUniformBallotBitCount'] = ['', 'GroupOperation', '']


def camel(name):
    return ''.join(p.capitalize() for p in name.split('_'))


def numbers(path):
    text, out = open(path).read(), {}
    for name, body in re.findall(r'\npub enum (\w+) \{\n(.*?)\n\}', text, re.S):
        out[name] = {k.lower(): int(v) for k, v in re.findall(r'(\w+) = (\d+)u32', body)}
    # Older names of the same numbers.
    for name, body in re.findall(r'\nimpl (\w+) \{\n(.*?)\n\}', text, re.S):
        for old, new in re.findall(r'pub const (\w+): Self = Self::(\w+);', body):
            out[name][old.lower()] = out[name][new.lower()]
    for name, body in re.findall(r'pub struct (\w+) : u32 \{(.*?)\}', text):
        out[name] = {camel(k).lower(): int(v) for k, v in re.findall(r'const (\w+) = (\d+)u32', body)}
    return out


def string(s):
    b = re.sub(r'\\(.)', r'\1', s[1:-1]).encode() + b'\0'
    b += b'\0' * (-len(b) % 4)
    return list(struct.unpack('<%dI' % (len(b) // 4), b))


def value(text, type):
    """The words of a number with an OpTypeInt or OpTypeFloat."""
    kind, bits = type
    if kind == 'float':
        text = text.replace('!', '')
        if re.fullmatch(r'-?0x[0-9a-fA-F.]+p[+-]?\d+', text): v = float.fromhex(text)
        else: v = float(text)
        exponent = re.search(r'p\+(\d+)$', text)
        special = exponent and int(exponent.group(1)) == {16: 16, 32: 128, 64: 1024}[bits]
        if special:  # how infinities and NaNs are written
            mantissa = {16: 10, 32: 23, 64: 52}[bits]
            digits = re.match(r'-?0x1\.?([0-9a-fA-F]*)p', text).group(1)
            part = int(digits or '0', 16) << max(0, mantissa - 4 * len(digits)) >> max(0, 4 * len(digits) - mantissa)
            n = (((1 << (bits - 1 - mantissa)) - 1) << mantissa) | part
            if text[0] == '-': n |= 1 << (bits - 1)
        else: n = int.from_bytes(struct.pack({16: '<e', 32: '<f', 64: '<d'}[bits], v), 'little')
    else:
        n = int(text, 0) & ((1 << max(bits, 32)) - 1)
    return [n & 0xffffffff] if bits <= 32 else [n & 0xffffffff, n >> 32]


def assemble(text, table):
    ids, types, constants, out = {}, {}, {}, []

    def ident(name):
        if name[1:].isdigit() and numeric: return ids.setdefault(name, int(name[1:]))
        return ids.setdefault(name, len(ids) + 1 + base)

    lines, tokens = [], [x for x in TOKEN.findall(text) if not x.startswith(';')]
    for i, x in enumerate(tokens):
        if re.match('Op[A-Z]', x) and tokens[i - 1] != '=' or tokens[i + 1:i + 2] == ['=']: lines.append([])
        lines[-1].append(x)
    used = [int(x[1:]) for t in lines for x in t if re.fullmatch(r'%\d+', x)]
    numeric, base = True, max(used, default=0)
    versions = re.search(r'Version: (\d+)\.(\d+)', text)
    for t in lines:
        result = None
        if t[1:2] == ['=']: result, t = t[0], t[2:]
        op = t[0][2:]
        code, args, words = table['Op'][op.lower()], t[1:], []
        if result:
            if args and not op.startswith('Type') and op not in ('ExtInstImport', 'Label', 'String', 'DecorationGroup'):
                type_name = args.pop(0)
                words.append(ident(type_name))
            words.append(ident(result))
        kinds, decoration = KINDS.get(op, ['']), None
        if op == 'TypeInt': types[result] = ('int', int(args[0]))
        if op == 'TypeFloat': types[result] = ('float', int(args[0]))
        if op in ('Constant', 'SpecConstant'):
            constants[result] = types[type_name]
            words += value(args[0], types[type_name])
            args = []
        for i, a in enumerate(args):
            kind = kinds[min(i, len(kinds) - 1)]
            if a.startswith('%'): words.append(ident(a))
            elif a.startswith('"'): words += string(a)
            elif re.match(r'-?\d', a) and kind != 'Dim':
                selector = constants.get(args[0]) if op == 'Switch' else None
                words += value(a, selector) if selector else value(a, ('int', 32))
            elif op == 'ExtInst': words.append(table['GlslStd450Op'][a.lower()])
            else:
                if kind == '?': kind = 'BuiltIn' if decoration == 'BuiltIn' else 'FunctionParameterAttribute' if decoration == 'FuncParamAttr' else 'LinkageType'
                if kind == 'Decoration': decoration = a
                n = 0
                for part in a.split('|'):
                    names = table[kind]
                    key = part.lower()
                    n |= names[key] if key in names else names[('dim' + key)]
                words.append(n)
        out += [(len(words) + 1) << 16 | code] + words
    version = (int(versions.group(1)) << 16 | int(versions.group(2)) << 8) if versions else 0x10300
    out = [0x07230203, version, 0, max(ids.values(), default=0) + 1, 0] + out
    return struct.pack('<%dI' % len(out), *out)


def main():
    table, failed = numbers(sys.argv[1]), 0
    os.makedirs(sys.argv[2], exist_ok=True)
    for path in sys.argv[3:]:
        name = os.path.join(sys.argv[2], re.sub(r'[^\w.-]+', '_', path.lstrip('./')).removesuffix('asm'))
        try: data = assemble(open(path, encoding='utf-8', errors='replace').read(), table)
        except Exception as e:
            failed += 1
            print('%s: %s %s' % (path, type(e).__name__, e), file=sys.stderr)
            continue
        with open(name, 'wb') as f: f.write(data)
        print(os.path.abspath(name))
    if failed: print('%d files not assembled' % failed, file=sys.stderr)


main()
