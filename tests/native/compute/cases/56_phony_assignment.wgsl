// Phony assignment (_ = expr) must execute side effects and accept references/composites
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> phony_hits: u32 = 0u;
var<workgroup> wg_unused: u32;

fn side_fn(v: u32) -> vec2<u32> {
    phony_hits += v;
    return vec2<u32>(v, v * 2u);
}

fn write_slot(idx: u32, v: u32) -> u32 {
    out[idx] = v;
    phony_hits += 1u;
    return v ^ 0x5555u;
}

@compute @workgroup_size(1)
fn main() {
    var local_v: u32 = 42u;
    let m = mat2x2<f32>(vec2<f32>(1.0, 2.0), vec2<f32>(3.0, 4.0));

    // Phony assignments to references, bindings, composites, and side-effecting calls
    _ = inp[0];
    _ = &local_v;
    _ = wg_unused;
    _ = m;
    _ = vec4<u32>(1u, 2u, 3u, 4u);
    _ = side_fn(inp[67u] + 10u);
    _ = side_fn(20u);
    _ = write_slot(5u, 0x12345u);

    for (var i = 0u; i < 4u; i++) {
        _ = side_fn(i + 1u);
    }

    out[0] = phony_hits;
    out[1] = local_v;
    out[2] = inp[1] + phony_hits;
}
