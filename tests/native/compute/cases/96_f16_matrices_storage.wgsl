// f16 matrices of every shape (including 3-row matrices in storage) and f16 <-> f32 matrix conversion
enable f16;

struct HalfMats {
    m23: mat2x3<f16>,
    m32: mat3x2<f16>,
    m33: mat3x3<f16>,
    m43: mat4x3<f16>,
    words: array<u32, 64>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: HalfMats;

@compute @workgroup_size(1)
fn main() {
    out.m23 = mat2x3<f16>(vec3<f16>(1.0h, 2.0h, 3.0h), vec3<f16>(4.0h, 5.0h, 6.0h));
    out.m32 = mat3x2<f16>(vec2<f16>(-1.0h, 0.5h), vec2<f16>(2.0h, -1.5h), vec2<f16>(0.25h, 1.0h));
    out.m33 = out.m23 * out.m32;
    out.m43 = mat4x3<f16>(
        vec3<f16>(1.0h, 0.0h, -1.0h),
        vec3<f16>(2.0h, 0.5h, -2.0h),
        vec3<f16>(3.0h, 1.0h, -3.0h),
        vec3<f16>(4.0h, 1.5h, -4.0h),
    );
    out.m43[2].y = 11.5h;

    let mf33 = mat3x3<f32>(out.m33);
    let mh33 = mat3x3<f16>(mf33 * 2.0);
    let v = out.m43 * vec4<f16>(1.0h, -1.0h, 2.0h, -0.5h);

    var k: u32 = 0u;
    for (var c = 0u; c < 3u; c++) {
        for (var r = 0u; r < 3u; r++) {
            out.words[k] = bitcast<u32>(i32(f32(mh33[c][r]) * 16.0)); k++;
        }
    }
    out.words[k] = bitcast<u32>(i32(f32(v.x) * 16.0)); k++;
    out.words[k] = bitcast<u32>(i32(f32(v.y) * 16.0)); k++;
    out.words[k] = bitcast<u32>(i32(f32(v.z) * 16.0)); k++;
    out.words[k] = inp[0];
}
