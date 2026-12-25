// The same numerators in 64 bits: Apple's compiler divides 32 bits when it can tell that the divisor has no more.
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 16u; i++) {
        let d = inp[192u + i] >> (2u * i);
        let a = 4294967295lu / u64(d);
        out[i] = u32(a) ^ u32(a >> 32u);
        let b = 4294967168lu % u64(i + 1u);
        out[16u + i] = u32(b) ^ u32(b >> 32u);
        let c = 4294967293li / i64(d);
        out[32u + i] = u32(c) ^ u32(c >> 32u);
        let e = -4294967295li / i64(i + 1u);
        out[48u + i] = u32(e) ^ u32(e >> 32u);
        let f = -4294967168li % i64(d);
        out[64u + i] = u32(f) ^ u32(f >> 32u);
        let g = vec2<u64>(4294967290lu, 7lu) / vec2<u64>(vec2<u32>(i + 1u, d));
        out[80u + i] = u32(g.x) ^ u32(g.y);
        let h = 4294967296lu / u64(i + 1u);
        out[96u + i] = u32(h) ^ u32(h >> 32u);
    }
}
