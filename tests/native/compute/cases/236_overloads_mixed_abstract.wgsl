enable f16;
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }
fn puth(v: f16) { put(u32(bitcast<vec2<f16>>(0u).x) * 0u + bitcast<u32>(vec2<f16>(v, 0.0h))); }

@compute @workgroup_size(1)
fn main() {
    let f = bitcast<f32>(input[34]);
    let h = f16(f);
    let u = input[6];
    putf(ldexp(f, 3));
    puth(ldexp(h, 2));
    let m = mix(vec2<f32>(f, f), vec2(2, 4), 0.5);
    putf(m.x); putf(m.y);
    put(clamp(u, 1, 10));
    put(extractBits(input[20], 4, 8));
    put(insertBits(input[20], 0xaa, 8, 8));
    let rf = refract(vec2<f16>(0.6h, -0.8h), vec2(0.0, 1.0), 0.75);
    puth(rf.x); puth(rf.y);
}
