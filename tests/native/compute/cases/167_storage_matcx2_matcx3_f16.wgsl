enable f16;

struct Record {
    a: mat3x2<f16>,
    b: mat2x3<f16>,
    c: vec3<f16>,
    d: f16,
    e: array<mat2x2<f16>, 2>,
}

@group(0) @binding(1) var<storage, read_write> records: array<Record>;

@compute @workgroup_size(4)
fn main(@builtin(global_invocation_id) id: vec3<u32>) {
    let k = f16(id.x + 1u);
    records[id.x].a = mat3x2(k, 2.0h, 3.0h, 4.0h * k, 5.0h, 6.0h);
    records[id.x].b[1] = vec3(k, k * 2.0h, k * 3.0h);
    records[id.x].c = records[id.x].b[1].zyx;
    records[id.x].d = records[id.x].a[1][1];
    records[id.x].e[id.x % 2u][1] = vec2(k);
}
