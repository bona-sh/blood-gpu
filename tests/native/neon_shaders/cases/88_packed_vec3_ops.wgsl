// Operations directly on vec3 fields in storage structs (packed_vec3 in Metal)
struct PackedEntry {
    a: u32,
    v: vec3<u32>,
    tail: u32,
    f: vec3<f32>,
    ftail: u32,
};

struct OutPacked {
    entries: array<PackedEntry, 4>,
    results: array<u32, 32>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: OutPacked;

fn sum_v3(x: vec3<u32>) -> u32 {
    return x.x + x.y * 10u + x.z * 100u;
}

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 4u; i++) {
        out.entries[i].a = 0x100u + i;
        out.entries[i].v = vec3<u32>(i + 1u, i + 10u, i + 20u);
        out.entries[i].tail = 0x200u + i;
        out.entries[i].f = vec3<f32>(f32(i) + 1.0, f32(i) + 2.5, -f32(i) - 0.5);
        out.entries[i].ftail = 0x300u + i;
    }

    let di = inp[65u]; // 1
    let dj = inp[66u]; // 2

    // Direct copy between packed vec3 fields, compound assign, swizzle, dynamic index R/W, ++
    out.entries[0].v = out.entries[2].v;
    out.entries[1].v += vec3<u32>(5u, 6u, 7u);
    out.entries[1].v[di] = 777u;
    out.entries[1].v[dj] += 100u;
    out.entries[2].v.x++;
    out.entries[2].f *= 2.0;
    out.entries[2].f[di] -= 1.5;

    let sw = out.entries[1].v.zyx;
    let scaled_f = out.entries[2].f + vec3<f32>(0.5, 1.0, -0.25);

    var k: u32 = 0u;
    for (var i = 0u; i < 4u; i++) {
        out.results[k] = sum_v3(out.entries[i].v); k++;
        out.results[k] = out.entries[i].v[di]; k++;
        out.results[k] = out.entries[i].tail; k++;
        out.results[k] = out.entries[i].ftail; k++;
    }
    out.results[k] = sw.x; k++; out.results[k] = sw.y; k++; out.results[k] = sw.z; k++;
    out.results[k] = bitcast<u32>(i32(scaled_f.x * 4.0)); k++;
    out.results[k] = bitcast<u32>(i32(scaled_f.y * 4.0)); k++;
    out.results[k] = bitcast<u32>(i32(scaled_f.z * 4.0)); k++;
}
