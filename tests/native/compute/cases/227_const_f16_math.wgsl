enable f16;
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }
fn puth(v: f16) { put(u32(bitcast<vec2<f16>>(0u).x) * 0u + bitcast<u32>(vec2<f16>(v, 0.0h))); }

const H0: f16 = abs(-3.5h);
const H1: f16 = mix(1.0h, 5.0h, 0.25h);
const H2: f16 = smoothstep(0.0h, 4.0h, 2.0h);
const H3: f16 = fma(2.0h, 3.0h, -1.5h);
const H4: f16 = ldexp(0.5h, 4i);
const H5 = frexp(3.0h);
const H6 = modf(-2.25h);
const H7: f16 = dot(vec2<f16>(1.0h, 2.0h), vec2<f16>(3.0h, 4.0h));
const H8: f16 = length(vec2<f16>(3.0h, 4.0h));
const H9: f16 = distance(vec2<f16>(1.0h, 1.0h), vec2<f16>(4.0h, 5.0h));
const H10: vec2<f16> = reflect(vec2<f16>(1.0h, -1.0h), vec2<f16>(0.0h, 1.0h));
const H11: vec2<f16> = faceForward(vec2<f16>(1.0h, 2.0h), vec2<f16>(1.0h, 0.0h), vec2<f16>(1.0h, 0.0h));
const HM: mat2x2<f16> = transpose(mat2x2<f16>(1.0h, 2.0h, 3.0h, 4.0h));
const HD: f16 = determinant(HM);

@compute @workgroup_size(1)
fn main() {
    puth(H0); puth(H1); puth(H2); puth(H3); puth(H4);
    puth(H5.fract); puti(H5.exp);
    puth(H6.fract); puth(H6.whole);
    puth(H7); puth(H8); puth(H9);
    puth(H10.x); puth(H10.y);
    puth(H11.x); puth(H11.y);
    puth(HM[0][1]); puth(HM[1][0]); puth(HD);
}
