// Every way to index memory: vectors, matrices, arrays, nested structs, pointers, dynamic and constant.

struct Inner {
    a: array<vec4<f32>, 3>,
    m: mat3x3<f32>,
    v: vec3<f32>,
    f: f32,
}

struct Outer {
    count: u32,
    inner: array<Inner, 2>,
    counters: array<atomic<i32>, 4>,
    rest: array<Inner>,
}

struct Uniforms {
    index: u32,
    signed_index: i32,
    table: array<vec4<u32>, 4>,
    m: mat4x4<f32>,
}

@group(0) @binding(0) var<uniform> u: Uniforms;
@group(0) @binding(1) var<storage, read_write> data: Outer;
@group(0) @binding(2) var<storage, read_write> matrices: array<mat2x4<f32>>;
@group(0) @binding(3) var<storage, read> packed: array<vec3<f32>>;

var<private> scratch: array<f32, 5>;
var<workgroup> shared_data: array<vec3<f32>, 6>;
var<workgroup> shared_struct: Inner;

fn bump(p: ptr<function, vec4<f32>>, i: u32) {
    (*p)[i] += 1.0;
}

fn add_shared(p: ptr<workgroup, array<vec3<f32>, 6>>, i: u32, v: vec3<f32>) {
    (*p)[i] += v;
}

fn choose(values: array<f32, 5>, i: i32) -> f32 {
    return values[i];
}

@compute @workgroup_size(4)
fn main(@builtin(local_invocation_index) local: u32) {
    let i = u.index;
    let s = u.signed_index;
    var local_vec = vec4<f32>(1.0, 2.0, 3.0, 4.0);
    bump(&local_vec, i);
    let p = &data.rest[i];
    (*p).v = (*p).v + packed[i];
    (*p).m[i] = data.inner[s].m[1];
    (*p).m[2][i] = data.inner[1].m[i][2];
    (*p).a[i].y = local_vec[i];
    (*p).a[1][i] = u.m[i][local];
    data.inner[i % 2u].f += u.m[s].z;
    atomicAdd(&data.counters[i], 1);
    let old = atomicExchange(&data.counters[local], s);
    data.count = u.table[i][local] + u32(old);
    matrices[i][s] = vec4<f32>(f32(arrayLength(&packed)));
    matrices[i + 1u] = matrices[i] * 2.0;
    scratch[i] = local_vec.x;
    shared_data[local] = vec3<f32>(choose(scratch, s));
    workgroupBarrier();
    add_shared(&shared_data, i, packed[local]);
    shared_struct.m[i] = shared_data[(local + 1u) % 6u];
    let value = shared_struct;
    data.rest[local].v = value.m[local];
}
