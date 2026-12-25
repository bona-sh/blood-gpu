// naga 29 refuses bitcast<vec2<f16>>(0x40003c00) and bitcast<f16>(1.5)
enable f16;
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn putf(v: f32) { put(bitcast<u32>(v)); }
fn puth(v: f16) { put(bitcast<u32>(vec2<f16>(v, 0.0h))); }

const A0: f32 = bitcast<f32>(0x3f800000);
const A1: u32 = bitcast<u32>(1.0);
const A2: f16 = bitcast<f16>(1.5);
const A3: vec2<f16> = bitcast<vec2<f16>>(vec2(1.0, 2.0));
const A4: vec2<f16> = bitcast<vec2<f16>>(0x40003c00);
const A5: u32 = bitcast<u32>(3000000000);

@compute @workgroup_size(1)
fn main() {
    putf(A0);
    put(A1);
    puth(A2);
    put(bitcast<u32>(A3));
    put(bitcast<u32>(A4));
    put(A5);
}
