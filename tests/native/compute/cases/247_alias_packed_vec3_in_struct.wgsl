alias V3 = vec3<u32>;
struct S {
    v: V3,
    w: u32,
}
@group(0) @binding(0) var<storage, read> src: array<S>;
@group(0) @binding(1) var<storage, read_write> dst: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let s = src[1];
    dst[0] = s.v.x;
    dst[1] = s.v.y;
    dst[2] = s.v.z;
    dst[3] = s.w;
}
