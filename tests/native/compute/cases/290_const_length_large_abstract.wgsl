// naga 29 narrows AbstractFloat length/distance/normalize through f32 and overflows.
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn putf(v: f32) { put(bitcast<u32>(v)); }

const BIG_LEN = length(vec2(3e20, 4e20));
const BIG_DIST = distance(vec2(0.0, 0.0), vec2(3e20, 4e20));
const BIG_NORM = normalize(vec2(3e20, 4e20));

@compute @workgroup_size(1)
fn main() {
    putf(f32(BIG_LEN));
    putf(f32(BIG_DIST));
    putf(f32(BIG_NORM.x));
    putf(f32(BIG_NORM.y));
}
