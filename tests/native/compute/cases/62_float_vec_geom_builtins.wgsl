// Float vector/geometric/rounding built-ins: dot, cross, normalize, reflect, refract, round-to-even, quantizeToF16
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

fn rf(i: u32) -> f32 {
    return bitcast<f32>(inp[i]);
}

fn push_r(k: ptr<function, u32>, v: f32) {
    out[*k] = bitcast<u32>(i32(round(v * 1000.0)));
    *k += 1u;
}

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    let a = vec3<f32>(rf(44u), rf(46u), rf(32u));  // (3, 4, 0) -> length = 5 exact
    let b = vec3<f32>(rf(34u), rf(37u), rf(36u));  // (1, -2, 2) -> length = 3 exact

    push_r(&k, dot(a, b));
    let cr = cross(a, b);
    push_r(&k, cr.x); push_r(&k, cr.y); push_r(&k, cr.z);
    push_r(&k, length(a));
    push_r(&k, distance(a, vec3<f32>(0.0, 0.0, 0.0)));
    let na = normalize(a); // (0.6, 0.8, 0.0)
    push_r(&k, na.x); push_r(&k, na.y); push_r(&k, na.z);

    let ff = faceForward(vec3<f32>(1.0, 2.0, 3.0), vec3<f32>(0.0, 1.0, 0.0), vec3<f32>(0.0, 1.0, 0.0));
    push_r(&k, ff.x); push_r(&k, ff.y); push_r(&k, ff.z);

    let rfl = reflect(vec3<f32>(1.0, -1.0, 0.0), vec3<f32>(0.0, 1.0, 0.0));
    push_r(&k, rfl.x); push_r(&k, rfl.y); push_r(&k, rfl.z);

    let rfr = refract(vec3<f32>(0.6, -0.8, 0.0), vec3<f32>(0.0, 1.0, 0.0), 0.5);
    push_r(&k, rfr.x); push_r(&k, rfr.y); push_r(&k, rfr.z);

    push_r(&k, mix(rf(46u), rf(47u), rf(40u)));     // mix(4, 8, 0.25) = 5.0
    push_r(&k, step(rf(36u), rf(44u)));              // 1.0
    push_r(&k, step(rf(44u), rf(36u)));              // 0.0
    push_r(&k, smoothstep(0.0, 4.0, rf(34u)));       // smoothstep(0,4,1) = 3*(0.25)^2 - 2*(0.25)^3 = 0.15625 -> 156
    push_r(&k, fma(rf(42u), rf(46u), rf(51u)));      // 1.5*4 + (-3.75) = 2.25
    push_r(&k, clamp(rf(50u), -2.0, 5.0));
    push_r(&k, saturate(rf(42u)));                   // 1.0
    push_r(&k, saturate(rf(39u)));                   // 0.0
    push_r(&k, abs(rf(51u)));
    push_r(&k, sign(rf(51u)));
    push_r(&k, sign(rf(32u)));
    push_r(&k, min(rf(37u), rf(38u)));
    push_r(&k, max(rf(37u), rf(38u)));

    // Rounding built-ins including WGSL round-to-even ties (1.5->2, 2.5->2, -1.5->-2, -2.5->-2)
    let rtests = array<f32, 6>(rf(42u), rf(42u) + 1.0, rf(43u), rf(43u) - 1.0, rf(51u), rf(50u));
    for (var i = 0u; i < 6u; i++) {
        let x = rtests[i];
        out[k] = bitcast<u32>(i32(floor(x))); k++;
        out[k] = bitcast<u32>(i32(ceil(x))); k++;
        out[k] = bitcast<u32>(i32(round(x))); k++;
        out[k] = bitcast<u32>(i32(trunc(x))); k++;
        push_r(&k, fract(x));
    }

    // quantizeToF16
    let qv = quantizeToF16(vec2<f32>(rf(50u), rf(51u)));
    out[k] = bitcast<u32>(i32(qv.x * 16.0)); k++;
    out[k] = bitcast<u32>(i32(qv.y * 16.0)); k++;
}
