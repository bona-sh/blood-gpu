// Compile-time const math & vector built-ins
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

const C_CLZ = countLeadingZeros(0x00010000u);
const C_CTZ = countTrailingZeros(0x00010000u);
const C_FLB_MAX = firstLeadingBit(0xffffffffu);
const C_CROSS = cross(vec3<f32>(1.0, 2.0, 3.0), vec3<f32>(4.0, 5.0, 6.0));
const C_FMA = fma(2.5, 4.0, -3.5);
const C_ROUND = round(2.5);
const C_FLOOR = floor(-3.25);
const C_CEIL = ceil(-3.25);
const C_TRUNC = trunc(-3.75);
const C_FRACT = fract(3.75);
const C_ALL = all(vec4<bool>(true, true, true, true));
const C_ANY = any(vec4<bool>(false, false, true, false));
const C_STEP = step(2.0, 3.0);
const C_SAT = saturate(1.5);
const C_SIGN = sign(-7);

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    out[k] = C_CLZ + inp[0]; k++;
    out[k] = C_CTZ; k++;
    out[k] = C_FLB_MAX; k++;
    out[k] = bitcast<u32>(i32(C_CROSS.x)); k++;
    out[k] = bitcast<u32>(i32(C_CROSS.y)); k++;
    out[k] = bitcast<u32>(i32(C_CROSS.z)); k++;
    out[k] = bitcast<u32>(i32(C_FMA * 16.0)); k++;
    out[k] = bitcast<u32>(i32(C_ROUND)); k++;
    out[k] = bitcast<u32>(i32(C_FLOOR)); k++;
    out[k] = bitcast<u32>(i32(C_CEIL)); k++;
    out[k] = bitcast<u32>(i32(C_TRUNC)); k++;
    out[k] = bitcast<u32>(i32(C_FRACT * 16.0)); k++;
    out[k] = select(0u, 1u, C_ALL); k++;
    out[k] = select(0u, 1u, C_ANY); k++;
    out[k] = bitcast<u32>(i32(C_STEP * 16.0)); k++;
    out[k] = bitcast<u32>(i32(C_SAT * 16.0)); k++;
    out[k] = bitcast<u32>(C_SIGN); k++;
}
