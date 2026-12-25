// Conversions of 64-bit integers and f16. A float outside of an integer type becomes the closest value it has.
enable f16;

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

fn put(at: u32, x: vec2<u64>) {
    out[at] = u32(x.x);
    out[at + 1u] = u32(x.x >> 32u);
    out[at + 2u] = u32(x.y);
    out[at + 3u] = u32(x.y >> 32u);
}

fn widen(x: i32) -> i64 {
    var y = i64(x);
    y *= 3li;
    return y;
}

@compute @workgroup_size(1)
fn main() {
    let five = inp[69];
    let minus = -i32(five);
    put(0u, vec2<u64>(u64(minus), u64(bitcast<u32>(minus))));
    put(4u, vec2<u64>(vec2<i64>(vec2<i32>(minus, 7))));
    put(8u, vec2<u64>(u64(widen(minus)), u64(i64(u32(minus)))));
    let large = f32(five) * 8589934592.0;
    put(12u, vec2<u64>(u64(large), u64(i64(-large))));
    put(16u, vec2<u64>(u64(-large), u64(five > 4u)));
    put(20u, vec2<u64>(u64(i64(f32(minus) - 0.5)), u64(f32(five) + 0.5)));
    let half = f16(five) * 0.5h;
    put(24u, vec2<u64>(u64(half), u64(i64(-half))));
    put(28u, vec2<u64>(vec2<f16>(half * 8.0h, -half)));
    let wide = u64(five) << 33u;
    out[32] = bitcast<u32>(f32(wide));
    out[33] = bitcast<u32>(f32(-i64(wide)));
    out[34] = bitcast<u32>(vec2<f16>(f16(-i64(five)), f16(u64(five) + 1lu)));
    out[35] = u32(bool(wide)) + 2u * u32(bool(wide >> 40u)) + 4u * u32(bool(half - 2.5h));
    out[36] = u32(i32(wide + u64(five)));
    out[37] = bitcast<u32>(vec2<f16>(clamp(half, 1.0h, 2.0h), select(half, -half, half > 2.0h)));
    var f = vec3<f16>(half, 1.0h, -4.0h);
    f *= 2.0h;
    f.y -= half;
    f = fma(f, vec3<f16>(2.0h), vec3<f16>(1.0h, 0.5h, 0.0h));
    out[38] = bitcast<u32>(f.xy);
    out[39] = bitcast<u32>(vec2<f16>(f.z, max(f.x, min(f.y, f.z))));
    out[40] = u32(dot(f, vec3<f16>(1.0h, 2.0h, -1.0h)));
    out[41] = bitcast<u32>(vec2<f16>(f.z % 3.0h, f.z / 4.0h));
    out[42] = u32(i32(-half * 100.0h)) + u32(vec2<f16>(half).y);
}
