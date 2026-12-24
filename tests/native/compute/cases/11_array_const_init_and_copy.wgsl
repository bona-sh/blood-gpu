// Array constructors, zero-initialization, value-copy semantics, const arrays
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

const LUT = array<u32, 8>(3u, 1u, 4u, 1u, 5u, 9u, 2u, 6u);

fn rotate_copy(src: array<u32, 6>, shift: u32) -> array<u32, 6> {
    var dst = array<u32, 6>();
    for (var i = 0u; i < 6u; i++) {
        dst[i] = src[(i + shift) % 6u];
    }
    return dst;
}

@compute @workgroup_size(1)
fn main() {
    var z = array<vec3<u32>, 4>();
    var a = array<u32, 6>(10u, 20u, 30u, 40u, 50u, 60u);
    var b = a;
    b[2] = 999u;

    let r = rotate_copy(a, inp[66u]); // shift 2

    var k: u32 = 0u;
    for (var i = 0u; i < 4u; i++) {
        out[k] = z[i].x + z[i].y + z[i].z; k++;
    }
    for (var i = 0u; i < 6u; i++) {
        out[k] = a[i]; k++;
        out[k] = b[i]; k++;
        out[k] = r[i]; k++;
    }
    // Dynamic index into const array
    for (var i = 0u; i < 8u; i++) {
        let idx = inp[64u + i] & 7u;
        out[k] = LUT[idx] * 10u + LUT[7u - idx]; k++;
    }
    out[k] = k;
}
