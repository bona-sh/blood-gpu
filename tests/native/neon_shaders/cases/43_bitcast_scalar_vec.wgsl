// Bitcasts across scalar and vector types (u32, i32, f32)
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    let u0 = inp[3];  // 0x80000000 (-0.0f / INT_MIN)
    let u1 = inp[20]; // 0x12345678
    let u2 = inp[21]; // 0xdeadbeef
    let u3 = inp[34]; // 1.0f

    // Scalar round-trips and identity bitcasts
    let f0 = bitcast<f32>(u0);
    let f3 = bitcast<f32>(u3);
    let i0 = bitcast<i32>(u0);
    let i2 = bitcast<i32>(u2);

    out[k] = bitcast<u32>(f0); k++;
    out[k] = bitcast<u32>(f3); k++;
    out[k] = bitcast<u32>(i0); k++;
    out[k] = bitcast<u32>(i2); k++;
    out[k] = bitcast<u32>(bitcast<i32>(f3)); k++;
    out[k] = bitcast<u32>(bitcast<f32>(i2)); k++;
    out[k] = bitcast<u32>(u1); k++;
    out[k] = bitcast<u32>(bitcast<f32>(bitcast<i32>(u1))); k++;

    // Negative zero sign bit preservation through bitcast
    let neg_zero = -0.0;
    out[k] = bitcast<u32>(neg_zero); k++;
    out[k] = bitcast<u32>(bitcast<f32>(0x80000000u)); k++;

    // Vector bitcasts: vec2, vec3, vec4
    let v4u = vec4<u32>(inp[34], inp[35], inp[36], inp[37]);
    let v4f = bitcast<vec4<f32>>(v4u);
    let v4i = bitcast<vec4<i32>>(v4f);
    let v4u_back = bitcast<vec4<u32>>(v4i);
    out[k] = v4u_back.x; k++; out[k] = v4u_back.y; k++;
    out[k] = v4u_back.z; k++; out[k] = v4u_back.w; k++;

    let v3i = vec3<i32>(bitcast<i32>(inp[20]), bitcast<i32>(inp[21]), bitcast<i32>(inp[3]));
    let v3u = bitcast<vec3<u32>>(v3i);
    let v3f = bitcast<vec3<f32>>(v3u);
    let v3u2 = bitcast<vec3<u32>>(v3f);
    out[k] = v3u2.x; k++; out[k] = v3u2.y; k++; out[k] = v3u2.z; k++;

    let v2f = vec2<f32>(bitcast<f32>(inp[42]), bitcast<f32>(inp[51]));
    let v2i = bitcast<vec2<i32>>(v2f);
    out[k] = bitcast<u32>(v2i.x); k++; out[k] = bitcast<u32>(v2i.y); k++;
}
