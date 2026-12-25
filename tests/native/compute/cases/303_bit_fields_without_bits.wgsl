// Fields of no bits, where the compiler can tell: the offset is 32 or more, or a signed field has a count of 0.
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let a = inp[200];
    let n = inp[201];
    let zero = n ^ n;
    let past = zero + 32u;
    out[0] = extractBits(a, 32u, 5u) + 1u;
    out[1] = extractBits(a, past, n) ^ a;
    out[2] = extractBits(a, 40u, n) + 3u;
    out[3] = u32(extractBits(i32(a), 32u, 5u)) + 1u;
    out[4] = u32(extractBits(i32(a), past, n)) ^ a;
    out[5] = u32(extractBits(i32(a), 5u, 0u)) + 2u;
    out[6] = u32(extractBits(i32(a), n, zero)) ^ n;
    out[7] = insertBits(a, n, 32u, 5u) + 1u;
    out[8] = insertBits(a, n, past, n);
    out[9] = u32(insertBits(i32(a), i32(n), 0xffffffffu, 5u)) ^ 6u;
    let v = extractBits(vec2<u32>(a, n), 32u, n) + vec2<u32>(1u, 2u);
    out[10] = v.x;
    out[11] = v.y;
    let s = extractBits(vec3<i32>(vec3<u32>(a, n, 7u)), past, 9u) - vec3<i32>(1i, 2i, 3i);
    out[12] = u32(s.x);
    out[13] = u32(s.y);
    out[14] = u32(s.z);
    let w = insertBits(vec4<u32>(a, n, a, n), vec4<u32>(n), past, 3u) ^ vec4<u32>(1u, 2u, 3u, 4u);
    out[15] = w.x;
    out[16] = w.y;
    out[17] = w.z;
    out[18] = w.w;
    for (var i = 0u; i < 5u; i++) {
        out[20u + i] = extractBits(a, i * 8u, 8u) ^ 0x100u;
        out[25u + i] = u32(extractBits(i32(a), i * 8u, 8u)) ^ 0x100u;
        out[30u + i] = insertBits(a, n, i * 8u, 8u) + 1u;
        out[35u + i] = u32(extractBits(i32(a), 4u, i)) + 1u;
        out[40u + i] = extractBits(a, 4u, i) + 1u;
        out[45u + i] = insertBits(a, n, 4u, i) + 1u;
    }
}
