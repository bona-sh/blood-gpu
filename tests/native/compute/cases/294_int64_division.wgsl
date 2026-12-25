// Scalars and vectors of 64 bits: / and % by zero give the left side and 0, and the lowest number by -1 gives itself and 0.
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
    let zero = inp[64];
    let seven = inp[71];
    let low = i64(zero + 1u) << 63u;
    let big = (u64(inp[200]) << 32u) | u64(inp[201]);
    put_u(0u, big / u64(seven));
    put_u(2u, big % u64(seven));
    put_u(4u, big / u64(zero));
    put_u(6u, big % u64(zero));
    put_i(8u, i64(big) / -i64(seven));
    put_i(10u, i64(big) % -i64(seven));
    put_i(12u, low / i64(-1));
    put_i(14u, low % i64(-1));
    put_i(16u, low / i64(zero));
    put_i(18u, low % i64(zero));
    let a = vec3<u64>(big, big >> 5u, u64(seven)) / vec3<u64>(u64(1000003), u64(zero), big);
    let b = vec2<i64>(low, -i64(seven)) % vec2<i64>(i64(-1), i64(4));
    put_u(20u, a.x);
    put_u(22u, a.y);
    put_u(24u, a.z);
    put_i(26u, b.x);
    put_i(28u, b.y);
    var c = big;
    c /= u64(9);
    c %= u64(5000000000lu);
    put_u(30u, c);
    var d = vec2<i64>(low, i64(big));
    d /= i64(-1);
    put_i(32u, d.x);
    put_i(34u, d.y);
}
