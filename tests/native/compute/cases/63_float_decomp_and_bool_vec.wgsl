// modf, frexp, ldexp, degrees, radians, all, any, and vector relational comparisons
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

fn rf(i: u32) -> f32 {
    return bitcast<f32>(inp[i]);
}

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;

    // modf scalar and vector
    let m0 = modf(rf(51u)); // -3.75 -> fract=-0.75, whole=-3.0
    out[k] = bitcast<u32>(i32(m0.fract * 16.0)); k++;
    out[k] = bitcast<u32>(i32(m0.whole * 16.0)); k++;

    let mv = modf(vec3<f32>(rf(42u), rf(51u), rf(50u))); // 1.5, -3.75, 12.5
    out[k] = bitcast<u32>(i32(mv.fract.x * 16.0)); k++;
    out[k] = bitcast<u32>(i32(mv.fract.y * 16.0)); k++;
    out[k] = bitcast<u32>(i32(mv.fract.z * 16.0)); k++;
    out[k] = bitcast<u32>(i32(mv.whole.x * 16.0)); k++;
    out[k] = bitcast<u32>(i32(mv.whole.y * 16.0)); k++;
    out[k] = bitcast<u32>(i32(mv.whole.z * 16.0)); k++;

    // frexp scalar and vector
    let f0 = frexp(rf(50u)); // 12.5 = 0.78125 * 2^4
    out[k] = bitcast<u32>(i32(f0.fract * 64.0)); k++;
    out[k] = bitcast<u32>(f0.exp); k++;

    let fv = frexp(vec2<f32>(rf(46u), rf(39u))); // 4.0 = 0.5 * 2^3, -0.5 = -0.5 * 2^0
    out[k] = bitcast<u32>(i32(fv.fract.x * 64.0)); k++;
    out[k] = bitcast<u32>(fv.exp.x); k++;
    out[k] = bitcast<u32>(i32(fv.fract.y * 64.0)); k++;
    out[k] = bitcast<u32>(fv.exp.y); k++;

    // ldexp scalar and vector
    let l0 = ldexp(rf(42u), 3); // 1.5 * 8 = 12.0
    let lv = ldexp(vec2<f32>(rf(44u), rf(39u)), vec2<i32>(2, -1)); // 12.0, -0.25
    out[k] = bitcast<u32>(i32(l0 * 16.0)); k++;
    out[k] = bitcast<u32>(i32(lv.x * 16.0)); k++;
    out[k] = bitcast<u32>(i32(lv.y * 16.0)); k++;

    // degrees / radians
    out[k] = bitcast<u32>(i32(round(degrees(rf(34u)) * 100.0))); k++; // 57.29578 -> 5730
    out[k] = bitcast<u32>(i32(round(radians(rf(52u)) * 1000.0))); k++; // 1.745329 -> 1745

    // all, any, and vector comparisons
    let va = vec4<f32>(1.0, 2.0, 3.0, 4.0);
    let vb = vec4<f32>(1.0, 5.0, 3.0, 2.0);
    let eq = va == vb;
    let lt = va < vb;
    let ge = va >= vb;
    out[k] = select(0u, 1u, all(eq)); k++;
    out[k] = select(0u, 1u, any(eq)); k++;
    out[k] = select(0u, 1u, all(va == va)); k++;
    out[k] = select(0u, 1u, any(va != va)); k++;
    out[k] = select(0u, 1u, all(vec4<bool>(true, true, true, true))); k++;
    out[k] = select(0u, 1u, any(lt)) | (select(0u, 2u, all(ge))); k++;
}
