// Two words are one number of 64 bits, the first word the low one.
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

fn put_u(at: u32, x: u64) {
    out[at] = u32(x);
    out[at + 1u] = u32(x >> 32u);
}

fn put_i(at: u32, x: i64) {
    out[at] = u32(x);
    out[at + 1u] = u32(x >> 32u);
}

@compute @workgroup_size(1)
fn main() {
    let words = vec4<u32>(inp[200], inp[201], inp[202], inp[203]);
    let a = bitcast<u64>(words.xy);
    let b = bitcast<vec2<i64>>(words);
    put_u(0u, a);
    put_u(2u, a + 1lu);
    put_i(4u, b.x);
    put_i(6u, b.y - b.x);
    let c = bitcast<vec2<u32>>(a * 3lu);
    out[8] = c.x;
    out[9] = c.y;
    let d = bitcast<vec4<i32>>(b >> vec2<u32>(3u, 40u));
    out[10] = u32(d.x);
    out[11] = u32(d.y);
    out[12] = u32(d.z);
    out[13] = u32(d.w / 2);
    put_i(14u, bitcast<i64>(a) >> 60u);
    put_u(16u, bitcast<u64>(vec2<f32>(1.5, -2.0)));
    let e = bitcast<vec2<f32>>(4611686019492741120lu + u64(inp[64]));
    out[18] = bitcast<u32>(e.x);
    out[19] = bitcast<u32>(e.y);
    let f = bitcast<vec2<u64>>(b);
    put_u(20u, f.x / 3lu);
    put_u(22u, f.y / 3lu);
}
