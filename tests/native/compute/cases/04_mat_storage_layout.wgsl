// Matrices stored in storage buffers (including 3-row matrices with 16-byte column stride)
struct MatPack {
    tag0: u32,
    m2x2: mat2x2<f32>,
    m2x3: mat2x3<f32>,
    m3x2: mat3x2<f32>,
    m3x3: mat3x3<f32>,
    m4x3: mat4x3<f32>,
    tag1: u32,
};

struct OutBuf {
    packed: MatPack,
    raw: array<u32, 128>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: OutBuf;

fn rf(i: u32) -> f32 {
    return bitcast<f32>(inp[128u + (i & 63u)]);
}

@compute @workgroup_size(1)
fn main() {
    out.packed.tag0 = 0x11223344u;
    out.packed.m2x2 = mat2x2<f32>(
        vec2<f32>(rf(36u), rf(37u)),
        vec2<f32>(rf(38u), rf(39u)),
    );
    out.packed.m2x3 = mat2x3<f32>(
        vec3<f32>(1.0, 2.0, 3.0),
        vec3<f32>(4.0, 5.0, 6.0),
    );
    out.packed.m3x2 = mat3x2<f32>(
        vec2<f32>(-1.0, -2.0),
        vec2<f32>(-3.0, -4.0),
        vec2<f32>(-5.0, -6.0),
    );
    out.packed.m3x3 = mat3x3<f32>(
        vec3<f32>(10.0, 11.0, 12.0),
        vec3<f32>(13.0, 14.0, 15.0),
        vec3<f32>(16.0, 17.0, 18.0),
    );
    out.packed.m4x3 = mat4x3<f32>(
        vec3<f32>(20.0, 21.0, 22.0),
        vec3<f32>(23.0, 24.0, 25.0),
        vec3<f32>(26.0, 27.0, 28.0),
        vec3<f32>(29.0, 30.0, 31.0),
    );
    out.packed.tag1 = 0x55667788u;

    // Mutate individual storage matrix columns and elements in place
    out.packed.m2x3[1] = vec3<f32>(40.0, 50.0, 60.0);
    out.packed.m3x3[1][2] = 155.0;
    out.packed.m4x3[2].y = 277.0;

    // Read back from storage and compute products to verify load layout matches store layout
    let a = out.packed.m2x3;
    let b = out.packed.m3x2;
    let c = a * b;
    let d = out.packed.m3x3 * vec3<f32>(1.0, 2.0, 3.0);
    let e = out.packed.m4x3 * vec4<f32>(1.0, -1.0, 2.0, -2.0);

    var k: u32 = 0u;
    for (var col = 0u; col < 3u; col++) {
        for (var row = 0u; row < 3u; row++) {
            out.raw[k] = bitcast<u32>(i32(c[col][row] * 4.0)); k++;
        }
    }
    out.raw[k] = bitcast<u32>(i32(d.x * 4.0)); k++;
    out.raw[k] = bitcast<u32>(i32(d.y * 4.0)); k++;
    out.raw[k] = bitcast<u32>(i32(d.z * 4.0)); k++;
    out.raw[k] = bitcast<u32>(i32(e.x * 4.0)); k++;
    out.raw[k] = bitcast<u32>(i32(e.y * 4.0)); k++;
    out.raw[k] = bitcast<u32>(i32(e.z * 4.0)); k++;
    out.raw[k] = k;
}
