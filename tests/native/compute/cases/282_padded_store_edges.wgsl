// naga 29 overwrites padding bytes on whole-struct/matrix/array stores.
struct TrailingVec3 {
    v: vec3<u32>,
}
struct MatWrap {
    m: mat2x3<f32>,
}
@group(0) @binding(0) var<storage, read> src: array<u32>;
@group(0) @binding(1) var<storage, read_write> out_tv: array<TrailingVec3, 4>;

@compute @workgroup_size(1)
fn main() {
    // Store whole struct with trailing vec3 padding
    out_tv[0] = TrailingVec3(vec3<u32>(src[1], src[5], src[6]));
    // Self-aliasing copy
    out_tv[0] = out_tv[0];
    // Zero-value store
    out_tv[1] = TrailingVec3();
    out_tv[2].v = vec3<u32>(src[7], src[8], src[9]);
}
