// draw: 3
// 301 and 303 in a vertex and a fragment shader.
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;
struct Between {
    @builtin(position) at: vec4f,
    @location(0) @interpolate(flat, either) a: vec4<u32>,
}
@vertex fn vs(@builtin(vertex_index) i: u32) -> Between {
    let three = inp[67];
    let none = three ^ three;
    let a = vec4<u32>(0xfffffffeu / three, 0xffffffc0u % three, u32(extractBits(i32(three), 1u, none)) + 5u, extractBits(three, none + 32u, 4u) + 6u);
    return Between(vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i & 2u) * 2.0 - 1.0, 0.0, 1.0), a);
}
@fragment fn fs(v: Between) -> @location(0) vec4f {
    let p = vec2<u32>(v.at.xy);
    if p.y == 0u {
        out[p.x] = 0xffffffffu / (p.x + 1u);
        out[16u + p.x] = 0xffffff90u % (p.x + 1u);
        out[32u + p.x] = insertBits(p.x, 7u, (p.x ^ p.x) + 32u, 4u) + 1u;
        if p.x < 4u { out[48u + p.x] = v.a[p.x]; }
    }
    return vec4f(1.0);
}
