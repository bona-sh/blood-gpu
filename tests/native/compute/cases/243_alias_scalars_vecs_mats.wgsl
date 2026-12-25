enable f16;
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }
fn puth(v: f16) { put(u32(bitcast<vec2<f16>>(0u).x) * 0u + bitcast<u32>(vec2<f16>(v, 0.0h))); }

alias U = u32;
alias F = f32;
alias H = f16;
alias V3 = vec3<F>;
alias M23 = mat2x3<F>;

fn mul_mv(m: M23, v: vec2<f32>) -> V3 { return m * v; }

@compute @workgroup_size(1)
fn main() {
    let u: U = input[6];
    let f: F = f32(u);
    let h: H = H(f);
    let m: M23 = mat2x3<f32>(V3(f, 1.0, 2.0), vec3<F>(3.0, 4.0, 5.0));
    let r = mul_mv(m, vec2<F>(1.0, 2.0));
    put(u); putf(r.x); putf(r.y); putf(r.z); puth(h);
}
