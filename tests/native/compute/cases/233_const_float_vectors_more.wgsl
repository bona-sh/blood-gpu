@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

const R0 = refract(vec2<f32>(0.6, -0.8), vec2<f32>(0.0, 1.0), 0.75);
const R1 = refract(vec2<f32>(0.9, -0.4358899), vec2<f32>(0.0, 1.0), 2.0); // k < 0 -> 0
const SM0 = smoothstep(2.0f, 0.0f, 1.5f); // low > high
const SM1 = smoothstep(2.0f, 0.0f, 3.0f);
const SM2 = smoothstep(2.0f, 0.0f, -1.0f);
const MX0 = mix(vec3<f32>(1.0, 2.0, 3.0), vec3<f32>(5.0, 6.0, 7.0), 0.25f);
const FF0 = faceForward(vec2<f32>(1.0, 2.0), vec2<f32>(1.0, 0.0), vec2<f32>(0.0, 1.0)); // dot == 0 -> -e1
const Q0 = quantizeToF16(-0.0f);
const Q1 = quantizeToF16(1.0009765625f);

@compute @workgroup_size(1)
fn main() {
    putf(R0.x); putf(R0.y);
    putf(R1.x); putf(R1.y);
    putf(SM0); putf(SM1); putf(SM2);
    putf(MX0.x); putf(MX0.y); putf(MX0.z);
    putf(FF0.x); putf(FF0.y);
    putf(Q0); putf(Q1);
}
