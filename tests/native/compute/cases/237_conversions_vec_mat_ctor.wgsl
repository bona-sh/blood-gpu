enable f16;
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }
fn puth(v: f16) { put(u32(bitcast<vec2<f16>>(0u).x) * 0u + bitcast<u32>(vec2<f16>(v, 0.0h))); }

struct S { a: f32, b: u32, c: f16 }

@compute @workgroup_size(1)
fn main() {
    let v = vec3(vec2(1, 2), 3.5);
    let m = mat2x2(1, 2, 3, 4);
    let a = array(1, 2u, 3);
    let s = S(1, 2, 3);
    putf(v.x); putf(v.y); putf(v.z);
    putf(m[0].x); putf(m[1].y);
    put(a[0]); put(a[1]); put(a[2]);
    putf(s.a); put(s.b); puth(s.c);
    // saturating float-to-int conversions
    puti(i32(bitcast<f32>(input[59])));
    puti(i32(bitcast<f32>(input[60])));
    put(u32(bitcast<f32>(input[59])));
    put(u32(bitcast<f32>(input[60])));
}
