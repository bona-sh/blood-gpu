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
    let vi = vec2<i32>(bitcast<i32>(input[4]), bitcast<i32>(input[3]));
    let si = bitcast<i32>(input[5]);
    let a0 = vi + si;
    let a1 = si + vi;
    let a2 = vi - si;
    let a3 = si - vi;
    let a4 = vi * si;
    let a5 = si * vi;
    let a6 = vi / si;
    let a7 = si / vec2<i32>(0i, si);
    let a8 = vi % si;
    puti(a0.x); puti(a0.y); puti(a1.x); puti(a2.y);
    puti(a3.x); puti(a4.x); puti(a5.y); puti(a6.x);
    puti(a7.x); puti(a7.y); puti(a8.x); puti(a8.y);
    let vh = vec2<f16>(1.5h, -2.5h);
    let sh = 2.0h;
    let b0 = vh * sh + sh / vh;
    puth(b0.x); puth(b0.y);
}
