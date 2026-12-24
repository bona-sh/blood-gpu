// naga 29 has no transpose or determinant in constants.
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn putf(v: f32) { put(bitcast<u32>(v)); }

const C0 = vec4<f32>(vec2<f32>(1.0, 2.0), 3.0, 4.0);
const C1 = vec4<f32>(5.0, vec2<f32>(6.0, 7.0), 8.0);
const M24 = mat2x4<f32>(C0, C1);
const MV = M24 * vec2<f32>(2.0, 3.0);
const VM = vec4<f32>(1.0, 1.0, 1.0, 1.0) * M24;
const MT = transpose(M24);
const M33 = mat3x3<f32>(1.0, 2.0, 0.0, 0.0, 3.0, 1.0, 2.0, 0.0, 4.0);
const DET3 = determinant(M33);
const M22 = mat2x2<f32>(1.0, 2.0, 3.0, 4.0) * mat2x2<f32>(5.0, 6.0, 7.0, 8.0);
const MS = M22 * 2.0f + mat2x2<f32>(1.0, 0.0, 0.0, 1.0);

@compute @workgroup_size(1)
fn main() {
    putf(MV.x); putf(MV.y); putf(MV.z); putf(MV.w);
    putf(VM.x); putf(VM.y);
    putf(MT[0].x); putf(MT[3].y);
    putf(DET3);
    putf(MS[0].x); putf(MS[0].y); putf(MS[1].x); putf(MS[1].y);
}
