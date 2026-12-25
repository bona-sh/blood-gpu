// A shift has the type of its left side, whatever the count is, and its results are used more than once here.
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

fn left(x: u64, n: u32) -> u64 {
    let y = x << n;
    return y ^ (y >> 3u);
}

fn right(x: vec3<i64>, n: vec3<u32>) -> vec3<i64> {
    let y = x >> n;
    return y - (y << vec3<u32>(1u, 2u, 3u));
}

@compute @workgroup_size(1)
fn main() {
    let five = inp[69];
    let a = u64(five) << 33u;
    put_u(0u, a);
    out[2] = u32(a >> 32u);
    out[3] = u32((a >> 32u) + (a >> 33u));
    let b = i64(-7) << (five + 35u);
    put_i(4u, b);
    out[6] = u32((b >> 36u) < i64(0));
    out[7] = u32((b * i64(1000)) >> 20u);
    var c = u64(inp[200]) << 31u;
    c >>= five;
    c <<= 9u;
    put_u(8u, c);
    c |= a >> (five * 2u);
    put_u(10u, c + c);
    let d = vec4<u64>(vec4<u32>(five, inp[201], inp[202], 1u)) << vec4<u32>(33u, 40u, five, 63u);
    put_u(12u, d.x);
    put_u(14u, d.y);
    put_u(16u, d.z + d.x);
    put_u(18u, d.w + (d.w >> 63u));
    put_u(20u, left(u64(inp[203]), 29u + five));
    let e = right(vec3<i64>(vec3<u32>(inp[204], inp[205], inp[206])) * vec3<i64>(-3000000000li, 5li, 77777777777li), vec3<u32>(five, 11u, 31u));
    put_i(22u, e.x);
    put_i(24u, e.y);
    put_i(26u, e.z);
    // The same with 32 bits, where the wrong type gives a wrong sign.
    let f = i32(inp[207]) >> five;
    let g = i32(five) << 29u;
    out[28] = u32(f);
    out[29] = u32((f - g) / 3);
    out[30] = u32((g >> 3u) / 5);
    out[31] = u32(f < g) + 2u * u32(max(f, g) == f) + 4u * u32(g < 0);
    // Only the lowest bits of the count matter: 6 for 64 bits, 5 for 32.
    let h = u64(five) << (five * 20u);
    put_u(32u, h);
    out[34] = u32(h >> 36u) + (five << (five * 20u));
}
