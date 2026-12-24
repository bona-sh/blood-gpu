@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    var m = mat4x4<f32>(
        vec4<f32>(1.0, 2.0, 3.0, 4.0),
        vec4<f32>(5.0, 6.0, 7.0, 8.0),
        vec4<f32>(9.0, 10.0, 11.0, 12.0),
        vec4<f32>(13.0, 14.0, 15.0, 16.0),
    );
    var m3 = mat3x3<f32>(
        vec3<f32>(1.0, -2.0, 3.0),
        vec3<f32>(-4.0, 5.0, -6.0),
        vec3<f32>(7.0, -8.0, 9.0),
    );

    // Dynamic column/row writes and reads driven by runtime storage input
    var k: u32 = 0u;
    for (var step = 0u; step < 8u; step++) {
        let c = inp[64u + step] & 3u;
        let r = inp[64u + step + 3u] & 3u;
        let delta = bitcast<f32>(inp[128u + 32u + step]);
        m[c][r] += delta;
        let col = m[c];
        out[k] = bitcast<u32>(i32(col[r] * 4.0));
        k++;
    }

    for (var step = 0u; step < 6u; step++) {
        let c = inp[64u + step] % 3u;
        let r = inp[64u + step + 1u] % 3u;
        m3[c][r] = m3[c][r] * 2.0 + 1.0;
        out[k] = bitcast<u32>(i32(m3[c][r] * 4.0));
        k++;
    }

    // Swap two columns dynamically
    let c0 = inp[65u]; // 1
    let c1 = inp[67u]; // 3
    let tmp = m[c0];
    m[c0] = m[c1];
    m[c1] = tmp;

    for (var c = 0u; c < 4u; c++) {
        for (var r = 0u; r < 4u; r++) {
            out[k] = bitcast<u32>(i32(m[c][r] * 4.0));
            k++;
        }
    }
    for (var c = 0u; c < 3u; c++) {
        for (var r = 0u; r < 3u; r++) {
            out[k] = bitcast<u32>(i32(m3[c][r] * 4.0));
            k++;
        }
    }
    out[k] = k;
}
