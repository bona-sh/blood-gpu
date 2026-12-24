// Transcendental & power/root float built-ins scaled by 1000 and rounded away from .5 edges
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
    let q025 = rf(40u); // 0.25
    let q050 = rf(38u); // 0.5
    let q075 = q025 + q050; // 0.75
    let q100 = rf(34u); // 1.0
    let q200 = rf(36u); // 2.0
    let q300 = rf(44u); // 3.0
    let q400 = rf(46u); // 4.0
    let q800 = rf(47u); // 8.0

    push_r(&k, sin(q075));
    push_r(&k, sin(q025));
    push_r(&k, cos(q075));
    push_r(&k, tan(q075));
    push_r(&k, asin(q050));
    push_r(&k, acos(q050));
    push_r(&k, atan(q100));
    push_r(&k, atan2(q100, q200));
    push_r(&k, atan2(-q100, -q200));
    push_r(&k, sinh(q100));
    push_r(&k, cosh(q100));
    push_r(&k, tanh(q100));
    push_r(&k, asinh(q100));
    push_r(&k, acosh(q200));
    push_r(&k, atanh(q050));
    push_r(&k, exp(q100));
    push_r(&k, exp2(q300));
    push_r(&k, log(q200));
    push_r(&k, log2(q800));
    push_r(&k, pow(q200, q300));
    push_r(&k, pow(q200 + q025, q100 + q050)); // 2.25^1.5 = 3.375
    push_r(&k, sqrt(q200));
    push_r(&k, inverseSqrt(q400));
    push_r(&k, inverseSqrt(q200));

    // Vector forms
    let vv = vec3<f32>(q025, q050, q075);
    let vs = sin(vv);
    let ve = exp(vv);
    push_r(&k, vs.x); push_r(&k, vs.y); push_r(&k, vs.z);
    push_r(&k, ve.x); push_r(&k, ve.y); push_r(&k, ve.z);
}
