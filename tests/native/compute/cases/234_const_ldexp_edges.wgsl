enable f16;
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }
fn puth(v: f16) { put(u32(bitcast<vec2<f16>>(0u).x) * 0u + bitcast<u32>(vec2<f16>(v, 0.0h))); }

const L0 = ldexp(0.5f, 128i);
const L1 = ldexp(0.0f, 128i);
const L2 = ldexp(1.0f, -126i);
const L3 = ldexp(1.0f, -1000i);
const L4 = ldexp(0.5h, 16i);
const L5 = ldexp(0.0h, 16i);
const L6 = ldexp(1.0h, -14i);
const L7 = ldexp(1.0h, -100i);
const L8 = ldexp(vec2(0.5, 0.25), vec2(4, 3));

@compute @workgroup_size(1)
fn main() {
    putf(L0); putf(L1); putf(L2); putf(L3);
    puth(L4); puth(L5); puth(L6); puth(L7);
    putf(f32(L8.x)); putf(f32(L8.y));
}
