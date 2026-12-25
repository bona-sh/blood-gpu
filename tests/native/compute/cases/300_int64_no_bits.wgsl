// extractBits and insertBits of nothing, where the compiler can tell: the count is 0, or the offset is past the last bit.
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let five = inp[69];
    let zero = five ^ five;
    let n = inp[201];
    let a = (u64(inp[200]) << 32u) | u64(n);
    let b = insertBits(a, a >> 9u, 64u, five);
    out[0] = u32(b);
    out[1] = u32(b >> 32u);
    let c = insertBits(i64(a), 77li, five, zero);
    out[2] = u32(c);
    out[3] = u32(c >> 32u);
    out[4] = u32(extractBits(a, 64u, five)) + 1u;
    out[5] = u32(extractBits(i64(a), n, zero)) + 1u;
    out[6] = u32(extractBits(a, five, 0u)) + 1u;
    var m = vec3<i64>(vec3<u32>(five, n, inp[200]));
    m |= vec3<i64>(1li, 2li, 3li) ^ extractBits(m, n, zero);
    out[7] = u32(m.x);
    out[8] = u32(m.y);
    out[9] = u32(m.z);
    var k = vec2<u64>(a, a << 1u);
    k ^= vec2<u64>(1lu, 2lu) + insertBits(k, k.yx, n | 64u, five);
    out[10] = u32(k.x);
    out[11] = u32(k.y);
    out[12] = u32(insertBits(a, a >> 3u, 60u, five) >> 32u);
    out[13] = u32(extractBits(i64(a), 60u, five) - 1li);
}
