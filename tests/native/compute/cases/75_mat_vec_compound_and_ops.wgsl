// Matrix + / - / scalar*mat / mat*scalar for all shapes + vector-scalar arithmetic
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    let s = bitcast<f32>(inp[36]); // 2.0

    let m23a = mat2x3<f32>(vec3<f32>(1.0, 2.0, 3.0), vec3<f32>(4.0, 5.0, 6.0));
    let m23b = mat2x3<f32>(vec3<f32>(-1.0, 0.5, -2.0), vec3<f32>(1.5, -3.0, 0.25));
    let m23_sum = (m23a + m23b) * s - 0.5 * m23a;

    let m34a = mat3x4<f32>(
        vec4<f32>(1.0, -1.0, 2.0, -2.0),
        vec4<f32>(0.5, 1.5, -0.5, 2.5),
        vec4<f32>(3.0, 0.0, -1.0, 1.0),
    );
    let m34_scaled = s * m34a - m34a * 0.5;

    for (var c = 0u; c < 2u; c++) {
        for (var r = 0u; r < 3u; r++) {
            out[k] = bitcast<u32>(i32(m23_sum[c][r] * 16.0)); k++;
        }
    }
    for (var c = 0u; c < 3u; c++) {
        for (var r = 0u; r < 4u; r++) {
            out[k] = bitcast<u32>(i32(m34_scaled[c][r] * 16.0)); k++;
        }
    }

    // Vector-scalar binary and compound ops
    var vu = vec4<u32>(10u, 20u, 30u, 40u);
    vu += 5u;
    vu *= 2u;
    vu -= 3u;
    let vu2 = 100u - vu;
    let vu3 = 3u * vu + 1u;

    var vi = vec3<i32>(-10, 5, -20);
    vi = -vi;
    vi += -3;
    let vi2 = 50 - vi;

    out[k] = vu.x; k++; out[k] = vu.y; k++; out[k] = vu.z; k++; out[k] = vu.w; k++;
    out[k] = vu2.x; k++; out[k] = vu2.y; k++; out[k] = vu2.z; k++; out[k] = vu2.w; k++;
    out[k] = vu3.x; k++; out[k] = vu3.y; k++; out[k] = vu3.z; k++; out[k] = vu3.w; k++;
    out[k] = bitcast<u32>(vi.x); k++; out[k] = bitcast<u32>(vi.y); k++; out[k] = bitcast<u32>(vi.z); k++;
    out[k] = bitcast<u32>(vi2.x); k++; out[k] = bitcast<u32>(vi2.y); k++; out[k] = bitcast<u32>(vi2.z); k++;
}
