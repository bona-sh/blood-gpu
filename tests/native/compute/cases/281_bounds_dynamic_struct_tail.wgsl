struct Tail {
    head: vec4<u32>,
    items: array<vec3<u32>>,
}
@group(0) @binding(0) var<storage, read> src: Tail;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let len = arrayLength(&src.items);
    let oob = len + 50u;
    let neg = bitcast<i32>(src.head.z); // -1
    output[0] = len;
    output[1] = src.items[oob].x;
    output[2] = src.items[oob].y;
    output[3] = src.items[oob].z;
    output[4] = src.items[neg][neg];
    output[5] = src.items[len - 1u].z;
}
