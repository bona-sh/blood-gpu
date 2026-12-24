// Deeply nested structs with vec3, matrices, fixed arrays, value vs pointer semantics
struct Leaf {
    pos: vec3<f32>,
    id: u32,
};

struct Mid {
    leaves: array<Leaf, 2>,
    xf: mat2x2<f32>,
};

struct Root {
    tag: u32,
    mids: array<Mid, 2>,
    footer: vec2<i32>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

fn mutate_by_value(r_in: Root) -> Root {
    var r = r_in;
    r.tag += 100u;
    r.mids[0].leaves[1].pos += vec3<f32>(1.0, 2.0, 3.0);
    r.mids[1].xf[0] *= 2.0;
    return r;
}

fn mutate_by_ptr(r: ptr<function, Root>, idx: u32) {
    (*r).mids[idx].leaves[0].id ^= 0xffu;
    (*r).footer.y -= 7;
}

@compute @workgroup_size(1)
fn main() {
    var z = Root(); // zero-value constructor
    z.tag = inp[65u]; // 1
    z.mids[0].leaves[0] = Leaf(vec3<f32>(1.0, -2.0, 0.5), 10u);
    z.mids[0].leaves[1] = Leaf(vec3<f32>(3.0, 4.0, -1.5), 20u);
    z.mids[0].xf = mat2x2<f32>(vec2<f32>(1.0, 2.0), vec2<f32>(3.0, 4.0));
    z.mids[1].leaves[0] = Leaf(vec3<f32>(-1.0, 0.25, 2.0), 30u);
    z.mids[1].leaves[1] = Leaf(vec3<f32>(0.5, -0.5, 1.0), 40u);
    z.mids[1].xf = mat2x2<f32>(vec2<f32>(-1.0, 0.5), vec2<f32>(2.0, -1.5));
    z.footer = vec2<i32>(15, -20);

    let copy_val = mutate_by_value(z);
    mutate_by_ptr(&z, inp[65u]); // idx = 1

    var k: u32 = 0u;
    out[k] = z.tag; k++;
    out[k] = copy_val.tag; k++;
    for (var m = 0u; m < 2u; m++) {
        for (var l = 0u; l < 2u; l++) {
            out[k] = z.mids[m].leaves[l].id; k++;
            out[k] = bitcast<u32>(i32(z.mids[m].leaves[l].pos.x * 4.0)); k++;
            out[k] = bitcast<u32>(i32(copy_val.mids[m].leaves[l].pos.y * 4.0)); k++;
            out[k] = bitcast<u32>(i32(copy_val.mids[m].leaves[l].pos.z * 4.0)); k++;
        }
    }
    out[k] = bitcast<u32>(i32(z.mids[1].xf[0].x * 4.0)); k++;
    out[k] = bitcast<u32>(i32(copy_val.mids[1].xf[0].x * 4.0)); k++;
    out[k] = bitcast<u32>(z.footer.x); k++;
    out[k] = bitcast<u32>(z.footer.y); k++;
    out[k] = bitcast<u32>(copy_val.footer.y); k++;
}
