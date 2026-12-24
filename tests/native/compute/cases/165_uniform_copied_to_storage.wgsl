// naga 29 copies the padding too, which no store may write.
struct Parts {
    m: mat3x2<f32>,
    v: vec3<f32>,
    n: mat2x3<f32>,
    k: f32,
}

struct Holder {
    parts: array<Parts, 2>,
}

@group(0) @binding(2) var<uniform> source: Holder;
@group(0) @binding(1) var<storage, read_write> result: Holder;

@compute @workgroup_size(1)
fn main() {
    var local = source;
    local.parts[0].m[1] = local.parts[1].v.xy;
    local.parts[1].n[0].y = 7.0;
    result = local;
    result.parts[0].v = source.parts[1].n[1];
}
