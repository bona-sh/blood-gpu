// Numerators from 0xffffff80 up, which round to 2^32 as a float: Apple's compiler divides them wrongly when it knows them.
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

const TOP = 0xffffffffu;
const PAIR = vec2<u32>(0xfffffff0u, 3u);

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 12u; i++) {
        let d = inp[192u + i] >> (2u * i);
        out[i] = 0xffffffffu / d;
        out[12u + i] = TOP % d;
        out[24u + i] = (TOP - 1u) / (d | 1u);
        out[36u + i] = 0xffffff80u % (i + 1u);
        out[48u + i] = 0xffffff80u / (i + 1u);
        out[60u + i] = 0xffffff7fu / (i + 1u);
        let v = PAIR / vec2<u32>(d, i);
        out[72u + i] = v.x ^ v.y;
        let w = vec3<u32>(0xffffffc1u) % vec3<u32>(i, i + 3u, d);
        out[84u + i] = w.x ^ (w.y << 3u) ^ (w.z << 7u);
        let m = vec4<u32>(d, 0xfffffffdu, i, 5u) / vec4<u32>(i, i + 3u, 3u, d);
        out[96u + i] = m.x ^ m.y ^ m.z ^ m.w;
        out[108u + i] = u32(-0x7fffffffi / i32(d)) ^ u32(-0x7fffffffi % i32(i));
    }
}
