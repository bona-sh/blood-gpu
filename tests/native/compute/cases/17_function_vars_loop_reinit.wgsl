// Function-scope var zero-initialization inside loops and nested blocks
// naga 29 zeroes a loop variable without initializer once, not in every iteration.
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

struct Small {
    x: u32,
    y: i32,
};

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    var outer_sum: u32 = 0u;

    for (var i = 0u; i < 6u; i++) {
        // Must be freshly zero-initialized on every loop iteration
        var fresh_u: u32;
        var fresh_v: vec3<u32>;
        var fresh_s: Small;
        var fresh_a: array<u32, 3>;

        if ((i & 1u) == 0u) {
            fresh_u = inp[64u + i] + 10u;
            fresh_v.y = 7u;
            fresh_s.y = -5;
            fresh_a[1] = 33u;
        }
        out[k] = fresh_u; k++;
        out[k] = fresh_v.x + fresh_v.y + fresh_v.z; k++;
        out[k] = fresh_s.x + bitcast<u32>(fresh_s.y); k++;
        out[k] = fresh_a[0] + fresh_a[1] + fresh_a[2]; k++;
        outer_sum += fresh_u + fresh_a[1];
    }

    // Explicit var<function> syntax inside nested blocks
    {
        var<function> fx: u32 = 100u;
        {
            var<function> fy: u32;
            fy += fx + inp[65u];
            out[k] = fy; k++;
        }
        out[k] = fx; k++;
    }
    out[k] = outer_sum;
}
