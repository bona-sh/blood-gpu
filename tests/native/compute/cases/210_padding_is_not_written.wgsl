// naga 29 copies the padding too, which no store may write.
struct Inner {
    a: vec3<u32>,
    @align(16) b: vec2<u32>,
}

struct Mixed {
    v: vec3<u32>,
    m: mat2x3<f32>,
    i: array<Inner, 2>,
    n: u32,
    w: array<vec3<u32>, 2>,
    @size(16) k: u32,
    p: vec3<u32>,
    q: u32,
}

@group(0) @binding(0) var<storage, read> source: array<Mixed, 2>;
@group(0) @binding(1) var<storage, read_write> result: array<Mixed, 6>;

@compute @workgroup_size(1)
fn main() {
    result[0] = source[1];
    result[1].v = source[1].v;
    result[1].m = source[1].m;
    result[2].i = source[0].i;
    result[2].w = source[0].w;
    result[3].m[1] = source[1].m[0];
    result[3].w[1] = source[0].v;
    var local = source;
    local[1].i[0].b.y = 5u;
    result[4] = local[1];
    result[5] = Mixed();
    result[5].p = vec3(1u);
}
