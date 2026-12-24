@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

@compute @workgroup_size(1)
fn main() {
    var v = vec2<i32>(bitcast<i32>(input[4]), 5i);
    v += 1;
    v -= 2;
    v *= 3;
    v /= 2;
    v %= 7;
    puti(v.x); puti(v.y);
    var u = vec2<u32>(input[20], input[21]);
    u &= vec2<u32>(0xffu, 0xf0u);
    u |= vec2<u32>(1u, 2u);
    u ^= vec2<u32>(3u, 4u);
    u <<= vec2<u32>(2u, 1u);
    u >>= vec2<u32>(1u, 2u);
    put(u.x); put(u.y);
    var m = mat2x2<f32>(1.0, 2.0, 3.0, 4.0);
    m *= 2;
    var fv = vec2<f32>(1.0, 2.0);
    fv *= m;
    putf(fv.x); putf(fv.y);
}
