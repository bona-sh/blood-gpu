// Arrays of vec3 and mat3x3/mat2x3 in storage, function, and workgroup memory (16-byte stride)
struct OutVec3Arrays {
    v3s: array<vec3<u32>, 6>,
    m3s: array<mat3x3<f32>, 2>,
    m23s: array<mat2x3<f32>, 2>,
    check: array<u32, 32>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: OutVec3Arrays;

var<workgroup> wg_v3: array<vec3<u32>, 6>;

@compute @workgroup_size(6)
fn main(@builtin(local_invocation_index) lid: u32) {
    wg_v3[lid] = vec3<u32>(inp[64u + lid] + 10u, inp[70u + lid] + 20u, inp[76u + lid] + 30u);
    workgroupBarrier();

    if (lid != 0u) {
        return;
    }

    for (var i = 0u; i < 6u; i++) {
        out.v3s[i] = wg_v3[5u - i];
    }
    // Partial mutation on middle vec3 must not corrupt neighbors
    out.v3s[2].y = 0xabcdef01u;
    out.v3s[3].x = 0x12345678u;

    out.m3s[0] = mat3x3<f32>(vec3<f32>(1.0, 2.0, 3.0), vec3<f32>(4.0, 5.0, 6.0), vec3<f32>(7.0, 8.0, 9.0));
    out.m3s[1] = mat3x3<f32>(vec3<f32>(-1.0, -2.0, -3.0), vec3<f32>(-4.0, -5.0, -6.0), vec3<f32>(-7.0, -8.0, -9.0));
    out.m3s[1][1] = vec3<f32>(40.0, 50.0, 60.0);

    out.m23s[0] = mat2x3<f32>(vec3<f32>(1.5, 2.5, 3.5), vec3<f32>(4.5, 5.5, 6.5));
    out.m23s[1] = out.m23s[0] * 2.0;
    out.m23s[1][0].z = -99.0;

    var k: u32 = 0u;
    for (var i = 0u; i < 6u; i++) {
        out.check[k] = out.v3s[i].x ^ out.v3s[i].y ^ out.v3s[i].z; k++;
    }
    let p = out.m3s[0] * out.m3s[1];
    for (var c = 0u; c < 3u; c++) {
        for (var r = 0u; r < 3u; r++) {
            out.check[k] = bitcast<u32>(i32(p[c][r] * 4.0)); k++;
        }
    }
    let v = out.m23s[1] * vec2<f32>(2.0, -1.0);
    out.check[k] = bitcast<u32>(i32(v.x * 4.0)); k++;
    out.check[k] = bitcast<u32>(i32(v.y * 4.0)); k++;
    out.check[k] = bitcast<u32>(i32(v.z * 4.0)); k++;
}
