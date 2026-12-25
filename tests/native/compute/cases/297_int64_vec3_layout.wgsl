// A vec3 of 64-bit integers takes 24 bytes, and what follows it in a struct may start right there.
struct In {
    before: array<vec4<u32>, 50>,
    a: vec3<u64>,
    b: u64,
    c: vec3<i64>,
    d: u32,
    e: array<vec3<u64>, 2>,
}

struct Out {
    a: vec3<u64>,
    b: u64,
    c: vec3<i64>,
    d: u32,
    e: vec3<u32>,
    f: u32,
}

@group(0) @binding(0) var<storage, read> inp: In;
@group(0) @binding(1) var<storage, read_write> out: Out;

@compute @workgroup_size(1)
fn main() {
    out.a = inp.a.zxy;
    out.b = inp.b;
    out.c = inp.c + vec3<i64>(inp.e[1]);
    out.c.y -= 1li;
    out.d = inp.d;
    let copy = inp.a;
    out.e = vec3<u32>(copy >> vec3<u32>(32u));
    out.f = u32(inp.e[0].z);
    out.a[1] *= 3lu;
}
