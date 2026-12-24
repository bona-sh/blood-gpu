#!/usr/bin/env python3
"""Writes COUNT small variations of the shaders in LIST to OUT, one change or a few each.
  mutate.py LIST OUT COUNT [SEED] [garbage]
Most changes keep the text close to valid WGSL, to look for shaders one compiler takes and the other refuses. With
`garbage` they are cuts, repeats and random bytes, to look for crashes and hangs."""
import os, random, re, struct, sys

TOKEN = re.compile(r'//[^\n]*|/\*.*?\*/|\s+|@?[A-Za-z_]\w*|0[xX][0-9a-fA-F.]+(?:[pP][+-]?\d+)?[iufh]?|(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?[iufh]?|&&|\|\||->|<<=?|>>=?|[-+*/%&|^=!<>]=|\+\+|--|.', re.S)
GROUPS = [g.split() for g in """
f32 i32 u32 bool f16 vec2f vec3f vec4f vec2i vec3u vec4u vec2<f32> vec3<f32> vec4<f32> vec4<i32> vec2<bool> mat2x2f mat3x3<f32> mat4x4<f32> mat2x4<f32> atomic<u32> atomic<i32> i64 u64 f64 array<f32,4> array<u32> sampler sampler_comparison
texture_2d<f32> texture_2d<i32> texture_2d<u32> texture_2d_array<f32> texture_3d<f32> texture_cube<f32> texture_cube_array<f32> texture_1d<f32> texture_depth_2d texture_depth_2d_array texture_depth_cube texture_multisampled_2d<f32> texture_depth_multisampled_2d texture_storage_2d<rgba8unorm,write> texture_storage_2d<r32uint,read_write> texture_storage_2d<r32uint,atomic> texture_storage_3d<rgba16float,read>
+ - * / % & | ^ << >> && || == != < > <= >=
= += -= *= /= %= &= |= ^= <<= >>=
0 1 2 3 4 7 -1 0u 1u 2u 1i 3i 0.0 1.0 2.5 1f 0.5f 1e39 1e10 4294967295u 4294967296 2147483648 0x80000000 31 32u 64 true false
if for while loop switch return break continue discard
var let const
uniform storage private workgroup function immediate read write read_write storage,read_write storage,read
@vertex @fragment @compute
@location @builtin @group @binding @size @align @id @interpolate @invariant @must_use @workgroup_size @blend_src @diagnostic
position vertex_index instance_index front_facing frag_depth sample_index sample_mask global_invocation_id local_invocation_id local_invocation_index workgroup_id num_workgroups subgroup_size subgroup_invocation_id num_subgroups subgroup_id primitive_index view_index barycentric clip_distances
flat linear perspective center centroid sample first either
abs acos asin atan ceil cos cosh degrees exp exp2 floor fract inverseSqrt log log2 quantizeToF16 radians round saturate sign sin sinh sqrt tan tanh trunc normalize length countOneBits countLeadingZeros firstLeadingBit firstTrailingBit reverseBits dpdx dpdy fwidth dpdxFine fwidthCoarse any all transpose determinant modf frexp arrayLength unpack4x8unorm pack4x8snorm pack2x16float unpack2x16float
min max pow step atan2 distance dot cross reflect ldexp dot4U8Packed extractBits
clamp mix smoothstep fma select faceForward refract insertBits
textureSample textureSampleLevel textureSampleBias textureSampleGrad textureSampleCompare textureSampleCompareLevel textureLoad textureStore textureGather textureGatherCompare textureDimensions textureNumLevels textureNumLayers textureNumSamples textureSampleBaseClampToEdge
atomicLoad atomicStore atomicAdd atomicSub atomicMax atomicMin atomicAnd atomicOr atomicXor atomicExchange atomicCompareExchangeWeak
workgroupBarrier storageBarrier textureBarrier subgroupBarrier workgroupUniformLoad
subgroupAdd subgroupMul subgroupMin subgroupMax subgroupAnd subgroupOr subgroupAll subgroupAny subgroupBallot subgroupBroadcast subgroupBroadcastFirst subgroupShuffle subgroupShuffleUp subgroupExclusiveAdd subgroupInclusiveMul quadBroadcast quadSwapX
.x .y .z .w .xy .xyz .xyzw .rgb .zyx .xg
( ) { } [ ] , ; : . -> & * ! ~ - ++ --
""".strip().splitlines()]
BY_WORD = {}
for g in GROUPS:
    for w in g: BY_WORD.setdefault(w, g)
ALL = [w for g in GROUPS for w in g]


def statements(tokens):
    """(start, end) of runs that end in a semicolon."""
    out, start = [], 0
    for i, t in enumerate(tokens):
        if t in '{};':
            if t == ';' and i > start: out.append((start, i + 1))
            start = i + 1
    return out


def mutate(rng, tokens, words):
    t = list(tokens)
    solid = [i for i, x in enumerate(t) if x.strip() and not x.startswith(('//', '/*'))]
    if not solid: return t
    how = rng.random()
    i = rng.choice(solid)
    if how < 0.30:  # a word for another of its kind
        known = [k for k in solid if t[k] in BY_WORD]
        if known:
            i = rng.choice(known)
            t[i] = rng.choice(BY_WORD[t[i]])
    elif how < 0.50:  # an identifier for another of the same file
        names = [k for k in solid if re.match(r'[A-Za-z_]', t[k])]
        if names: t[rng.choice(names)] = rng.choice(words)
    elif how < 0.60: t[i] = ''
    elif how < 0.66: t.insert(i, t[i])
    elif how < 0.72: t[i] = rng.choice(ALL)
    elif how < 0.76: t.insert(i, ' ' + rng.choice(ALL) + ' ')
    elif how < 0.90:
        runs = statements(t)
        if runs:
            a, b = rng.choice(runs)
            if rng.random() < 0.5: t[a:b] = []
            elif rng.random() < 0.5: t[a:a] = t[a:b]
            else:
                c, d = rng.choice(runs)
                t[c:c] = t[a:b]
    else:  # a number, and what the file does with it
        numbers = [k for k in solid if t[k][0].isdigit()]
        if numbers: t[rng.choice(numbers)] = rng.choice(GROUPS[4])
    return t


def mutate_spirv(rng, data):
    """One instruction dropped, repeated, moved or with another operand or opcode."""
    words = list(struct.unpack('<%dI' % (len(data) // 4), data[:len(data) // 4 * 4]))
    insts, at = [], 5
    while at < len(words):
        n = max(1, words[at] >> 16)
        insts.append(words[at:at + n])
        at += n
    if not insts: return data
    i, how = rng.randrange(len(insts)), rng.random()
    inst = insts[i]
    if how < 0.15: del insts[i]
    elif how < 0.25: insts.insert(i, list(inst))
    elif how < 0.35: insts.insert(rng.randrange(len(insts)), insts.pop(i))
    elif how < 0.50:  # the opcode of an instruction of the same length
        same = [x for x in insts if len(x) == len(inst)]
        inst[0] = rng.choice(same)[0]
    elif len(inst) > 1:
        k = rng.randrange(1, len(inst))
        if how < 0.85: inst[k] = rng.randrange(1, max(2, words[3]))
        else: inst[k] = rng.choice([0, 1, 2, 3, 4, 7, 16, 31, 32, 64, 0x7fffffff, 0x80000000, 0xffffffff])
    return struct.pack('<%dI' % (5 + sum(map(len, insts))), *words[:5], *(w for x in insts for w in x))


def garbage(rng, data):
    b = bytearray(data)
    for _ in range(rng.randint(1, 4)):
        if not b: break
        i, how = rng.randrange(len(b)), rng.random()
        n = rng.randint(1, max(1, min(len(b) - i, 200)))
        if how < 0.25: del b[i:]
        elif how < 0.45: del b[i:i + n]
        elif how < 0.60: b[i:i] = b[i:i + n] * rng.choice([1, 2, 50])
        elif how < 0.80: b[i] = rng.randrange(256)
        elif how < 0.90: b[i:i] = bytes(rng.randrange(256) for _ in range(rng.randint(1, 8)))
        else: b[i:i] = rng.choice([b'(', b'{', b'[', b'<', b'-', b'!', b'&', b'/*', b'vec4<', b'array<', b'if(true){', b'1+', b'0x', b'\xff\xff\xff\xff', b'\0\0\0\0']) * rng.choice([1, 5, 300, 20000])
    return bytes(b)


def main():
    paths = [l.strip() for l in open(sys.argv[1]) if l.strip()]
    out, count = sys.argv[2], int(sys.argv[3])
    rng = random.Random(int(sys.argv[4]) if len(sys.argv) > 4 else 1)
    rubbish = 'garbage' in sys.argv
    os.makedirs(out, exist_ok=True)
    sources = [(p, open(p, 'rb').read()) for p in paths]
    parsed = {}
    for n in range(count):
        path, data = rng.choice(sources)
        ext = os.path.splitext(path)[1]
        if rubbish: new = garbage(rng, data)
        elif ext == '.spv':
            new = data
            for _ in range(rng.choice([1, 1, 1, 2])): new = mutate_spirv(rng, new)
        else:
            if path not in parsed:
                tokens = TOKEN.findall(data.decode('utf-8', 'replace'))
                parsed[path] = tokens, sorted({t for t in tokens if re.match(r'[A-Za-z_]', t)}) or ['x']
            tokens, words = parsed[path]
            for _ in range(rng.choice([1, 1, 1, 2])): tokens = mutate(rng, tokens, words)
            new = ''.join(tokens).encode()
        with open(f'{out}/{n:06d}{ext}', 'wb') as f: f.write(new)


main()
