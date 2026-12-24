// Compile-time const expressions: 64-bit abstract ints, vectors, matrices, core const arithmetic
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

const BIG_SHIFT = (1 << 40) >> 24;               // 65536 via 64-bit AbstractInt
const BIG_MUL = (1000000 * 1000000) / 10000000;  // 100000 via 64-bit AbstractInt
const NEG_MIN: i32 = -2147483648;
const C_VEC = vec4<u32>(1u, 2u, 3u, 4u) * 3u + vec4<u32>(10u);
const C_DOT = dot(vec3<i32>(2, -3, 5), vec3<i32>(4, 7, -2));
const C_MAT = mat2x2<f32>(vec2<f32>(2.0, 1.0), vec2<f32>(3.0, 4.0));
const C_MV = C_MAT * vec2<f32>(2.0, -3.0);
const C_ONE = countOneBits(0x12345678u);
const C_REV = reverseBits(0x12345678u);
const C_FLB = firstLeadingBit(0x00010000u);
const C_FTB = firstTrailingBit(0x00010000u);
const C_SEL = select(111u, 222u, BIG_SHIFT > 1000);
const C_ARR = array<u32, 4>(u32(BIG_SHIFT), u32(BIG_MUL), C_ONE, C_SEL);

@compute @workgroup_size(1)
fn main() {
    const LOCAL_C = (3 * 7 + 5) << 2;
    const LOCAL_ABS = abs(-42);
    const LOCAL_CLAMP = clamp(150, -10, 100);

    let dyn = inp[64u]; // 0
    var k: u32 = 0u;
    out[k] = u32(BIG_SHIFT) + dyn; k++;
    out[k] = u32(BIG_MUL); k++;
    out[k] = bitcast<u32>(NEG_MIN); k++;
    out[k] = C_VEC.x; k++; out[k] = C_VEC.y; k++; out[k] = C_VEC.z; k++; out[k] = C_VEC.w; k++;
    out[k] = bitcast<u32>(C_DOT); k++;
    out[k] = bitcast<u32>(i32(C_MV.x)); k++;
    out[k] = bitcast<u32>(i32(C_MV.y)); k++;
    out[k] = C_ONE; k++;
    out[k] = C_REV; k++;
    out[k] = C_FLB; k++;
    out[k] = C_FTB; k++;
    out[k] = C_SEL; k++;
    out[k] = C_ARR[inp[65u]]; k++;
    out[k] = u32(LOCAL_C); k++;
    out[k] = u32(LOCAL_ABS); k++;
    out[k] = u32(LOCAL_CLAMP); k++;
}
