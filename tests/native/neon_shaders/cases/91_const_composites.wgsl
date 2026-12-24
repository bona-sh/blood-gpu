// Compile-time const composites: matrix products, nested arrays, structs, swizzles, indexing
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

struct Cfg {
    v: vec4<u32>,
    a: array<u32, 3>,
};

const M_A = mat2x3<f32>(vec3<f32>(1.0, 2.0, 3.0), vec3<f32>(4.0, 5.0, 6.0));
const M_B = mat3x2<f32>(vec2<f32>(1.0, -1.0), vec2<f32>(2.0, 0.5), vec2<f32>(-0.5, 1.0));
const M_P = M_A * M_B;
const CFG = Cfg(vec4<u32>(10u, 20u, 30u, 40u), array<u32, 3>(7u, 8u, 9u));
const SWZ = CFG.v.wzyx;
const NEST = array<array<u32, 2>, 2>(array<u32, 2>(11u, 22u), array<u32, 2>(33u, 44u));
const NEST_EL = NEST[1][0];
const M_EL = M_P[2][1];

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    for (var c = 0u; c < 3u; c++) {
        for (var r = 0u; r < 3u; r++) {
            out[k] = bitcast<u32>(i32(M_P[c][r] * 16.0)); k++;
        }
    }
    out[k] = SWZ.x + inp[0]; k++;
    out[k] = SWZ.y; k++;
    out[k] = SWZ.z; k++;
    out[k] = SWZ.w; k++;
    out[k] = CFG.a[2]; k++;
    out[k] = NEST_EL; k++;
    out[k] = bitcast<u32>(i32(M_EL * 16.0)); k++;
}
