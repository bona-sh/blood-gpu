// Shadowing WGSL predeclared built-in names in local/struct/function scopes
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

struct BuiltinFields {
    min: u32,
    max: u32,
    abs: u32,
    clamp: u32,
    dot: u32,
    select: u32,
};

fn compute_with_shadows(a: u32, b: u32) -> u32 {
    // Use real built-ins before shadowing them
    let real_min = min(a, b);
    let real_max = max(a, b);
    let real_sel = select(a, b, a < b);

    var acc = real_min + real_max * 2u + real_sel * 3u;
    {
        let min = a + 100u;
        let max = b + 200u;
        let abs = min + max;
        let clamp = abs * 2u;
        let select = clamp - 7u;
        let dot = select ^ 0x55u;
        acc += dot;
    }
    return acc;
}

@compute @workgroup_size(1)
fn main() {
    let a = inp[68u] + 5u;
    let b = inp[72u] + 2u;
    var bf = BuiltinFields(a, b, a + b, a * b, a ^ b, a | b);

    // Shadow built-in name inside nested block while accessing struct fields
    var k: u32 = 0u;
    out[k] = compute_with_shadows(a, b); k++;
    out[k] = bf.min; k++;
    out[k] = bf.max; k++;
    out[k] = bf.abs; k++;
    out[k] = bf.clamp; k++;
    out[k] = bf.dot; k++;
    out[k] = bf.select; k++;
    out[k] = min(bf.min, bf.max); k++;
    out[k] = max(bf.clamp, bf.dot); k++;
}
