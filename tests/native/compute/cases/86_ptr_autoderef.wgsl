// WGSL pointer auto-deref (p.field, p[i]) on structs, arrays, vectors, and matrices
struct Box {
    v: vec4<u32>,
    arr: array<u32, 4>,
    m: mat2x2<f32>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

fn mutate_box(b: ptr<function, Box>, idx: u32) {
    // Auto-dereference without (*b)
    b.v.y += 100u;
    b.v[idx] *= 3u;
    b.arr[idx] += 55u;
    b.m[1].x = -7.5;
    let vp: ptr<function, vec4<u32>> = &b.v;
    vp.w = 999u;
    vp[0] += 11u;
    let ap: ptr<function, array<u32, 4>> = &b.arr;
    ap[0] = 777u;
}

@compute @workgroup_size(1)
fn main() {
    var box = Box(
        vec4<u32>(1u, 2u, 3u, 4u),
        array<u32, 4>(10u, 20u, 30u, 40u),
        mat2x2<f32>(vec2<f32>(1.0, 2.0), vec2<f32>(3.0, 4.0)),
    );
    mutate_box(&box, inp[66u]); // idx = 2

    var k: u32 = 0u;
    out[k] = box.v.x; k++; out[k] = box.v.y; k++; out[k] = box.v.z; k++; out[k] = box.v.w; k++;
    for (var i = 0u; i < 4u; i++) { out[k] = box.arr[i]; k++; }
    out[k] = bitcast<u32>(i32(box.m[0][0] * 4.0)); k++;
    out[k] = bitcast<u32>(i32(box.m[0][1] * 4.0)); k++;
    out[k] = bitcast<u32>(i32(box.m[1][0] * 4.0)); k++;
    out[k] = bitcast<u32>(i32(box.m[1][1] * 4.0)); k++;
}
