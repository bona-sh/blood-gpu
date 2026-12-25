// The compiler evaluates these itself.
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

const a: u64 = 5lu << 33u;
const b = (0x7000000000lu | 9lu) - 3lu * 1000000000000lu / 7lu;
const c: i64 = -9000000000li / 7li % 1000000007li;
const d = vec3<i64>(-1li, 5000000000li, 7li) * vec3<i64>(3li, 3li, -3li);
const e = d >> vec3<u32>(1u, 2u, 3u);
const f = a > 4294967296lu;

@compute @workgroup_size(1)
fn main() {
    const g = min(a, b) ^ ~max(a, 77lu);
    const h = clamp(c, -5000000000li, -4000000000li) + abs(c) + sign(c);
    put_u(0u, a);
    put_u(2u, b);
    put_i(4u, c);
    put_i(6u, d.x + e.x);
    put_i(8u, d.y + e.y);
    put_i(10u, d.z + e.z);
    out[12] = u32(f);
    out[13] = u32(a >> 32u);
    out[14] = u32(i32(-3li)) + u32(bool(7lu));
    put_u(16u, g);
    put_i(18u, h);
    out[20] = bitcast<u32>(f32(a));
    put_u(22u, countOneBits(b) + countLeadingZeros(a) * 100lu + countTrailingZeros(a) * 10000lu);
    put_u(24u, reverseBits(a));
    put_u(26u, firstLeadingBit(a) + firstTrailingBit(a) * 100lu);
    put_i(28u, firstLeadingBit(-5000000000li));
    put_u(30u, extractBits(a, 32u, 4u));
    put_u(32u, insertBits(a, 9lu, 60u, 4u));
    put_i(34u, extractBits(-5000000000li, 30u, 12u));
    put_i(36u, dot(d, e));
    put_i(38u, select(c, d.y, c < 0li) - i64(inp[69]));
    put_u(40u, u64(-1li) - u64(inp[69]));
}
