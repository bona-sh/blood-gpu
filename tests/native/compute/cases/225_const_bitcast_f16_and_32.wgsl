enable f16;
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }
fn puth(v: f16) { put(u32(bitcast<vec2<f16>>(0u).x) * 0u + bitcast<u32>(vec2<f16>(v, 0.0h))); }

const B0: f32 = bitcast<f32>(0x3f800000u);
const B1: u32 = bitcast<u32>(-1.0f);
const B2: i32 = bitcast<i32>(0x80000000u);
const B3: vec2<f16> = bitcast<vec2<f16>>(0x40003c00u);
const B4: u32 = bitcast<u32>(vec2<f16>(1.0h, 2.0h));
const B5: i32 = bitcast<i32>(vec2<f16>(1.0h, -2.0h));
const B6: f32 = bitcast<f32>(vec2<f16>(0.0h, 1.875h));
const B7: vec4<f16> = bitcast<vec4<f16>>(vec2<u32>(0x40003c00u, 0xc000bc00u));
const B8: vec2<u32> = bitcast<vec2<u32>>(vec4<f16>(1.0h, 2.0h, -1.0h, -2.0h));
const B9: vec2<i32> = bitcast<vec2<i32>>(vec4<f16>(1.0h, 2.0h, -1.0h, -2.0h));
const B10: f16 = bitcast<f16>(1.5h);
const B11: vec3<f16> = bitcast<vec3<f16>>(vec3<f16>(1.0h, -2.0h, 0.5h));

@compute @workgroup_size(1)
fn main() {
    putf(B0); put(B1); puti(B2);
    put(bitcast<u32>(B3));
    put(B4); puti(B5); putf(B6);
    let r3 = bitcast<vec2<f16>>(input[1] * 0x40003c00u);
    put(bitcast<u32>(r3));
    let r4 = bitcast<u32>(vec2<f16>(f16(input[1]), f16(input[5])));
    put(r4);
    put(bitcast<u32>(B7.xy)); put(bitcast<u32>(B7.zw));
    put(B8.x); put(B8.y);
    puti(B9.x); puti(B9.y);
    puth(B10);
    puth(B11.x); puth(B11.y); puth(B11.z);
    let r8 = bitcast<vec2<u32>>(vec4<f16>(f16(input[1]), f16(input[5]), -f16(input[1]), -f16(input[5])));
    put(r8.x); put(r8.y);
}
