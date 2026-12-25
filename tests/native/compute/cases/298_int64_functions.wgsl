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
    let a = (u64(inp[200]) << 32u) | u64(inp[201]);
    let b = i64((u64(inp[202] | 0x80000000u) << 32u) | u64(inp[203]));
    let c = vec3<i64>(b, i64(a), i64(inp[69]) - 9li);
    let d = vec3<u64>(a, a >> 40u, u64(inp[64]));
    put_u(0u, countOneBits(a));
    put_u(2u, countLeadingZeros(a >> 20u));
    put_u(4u, countTrailingZeros(a << 41u));
    put_u(6u, countTrailingZeros(d.z));
    put_u(8u, reverseBits(a));
    put_u(10u, firstLeadingBit(a >> 13u));
    put_u(12u, firstLeadingBit(d.z));
    put_u(14u, firstTrailingBit(a << 37u));
    put_i(16u, firstLeadingBit(b));
    put_i(18u, firstLeadingBit(c.z));
    put_i(20u, firstTrailingBit(b << 50u));
    put_i(22u, abs(b));
    put_i(24u, sign(b));
    put_u(26u, extractBits(a, 27u, 33u));
    put_i(28u, extractBits(b, 20u, 44u));
    put_u(30u, extractBits(a, 60u, 40u));
    put_u(32u, insertBits(a, a >> 7u, 25u, 38u));
    put_i(34u, insertBits(b, 5li, 63u, 9u));
    put_i(36u, dot(c, c.zxy));
    put_u(38u, dot(d.xy, d.yx));
    let e = clamp(c, vec3<i64>(-5000000000li), vec3<i64>(5000000000li));
    put_i(40u, e.x);
    put_i(42u, e.y);
    put_i(44u, e.z);
    let f = select(min(d, d.yzx), max(d, d.zxy), vec3<bool>(true, false, true));
    put_u(46u, f.x);
    put_u(48u, f.y);
    put_u(50u, f.z);
    let g = -c;
    put_i(52u, g.x);
    put_i(54u, ~g.y);
    let h = abs(c) + countOneBits(c) * firstLeadingBit(c);
    put_i(56u, h.x);
    put_i(58u, h.y);
    put_i(60u, h.z);
    out[62] = u32(b < i64(a)) + 2u * u32(u64(b) < a) + 4u * u32(all(c == c)) + 8u * u32(any(d < d.yzx));
}
