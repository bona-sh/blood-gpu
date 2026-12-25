// Out-of-range indexing in compound assignments, ++/--, nested arrays, and let-bound pointers
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    var a = array<u32, 4>(10u, 20u, 30u, 40u);
    var a2d = array<array<u32, 3>, 2>(
        array<u32, 3>(1u, 2u, 3u),
        array<u32, 3>(4u, 5u, 6u),
    );
    let oob_hi = inp[74u]; // 10
    let oob_max = inp[2];  // 0xffffffff
    let oob_neg = bitcast<i32>(inp[2]); // -1

    a[oob_hi] += 5u;
    a[oob_max]++;
    let p = &a[oob_neg];
    *p += 100u;

    a2d[oob_hi][oob_hi] *= 10u;
    a2d[oob_neg][oob_neg] += 7u;

    // Out-of-range compound on storage output
    out[1023] = 50u;
    out[oob_max] += 7u;

    var k: u32 = 0u;
    for (var i = 0u; i < 4u; i++) { out[k] = a[i]; k++; }
    for (var i = 0u; i < 2u; i++) {
        for (var j = 0u; j < 3u; j++) {
            out[k] = a2d[i][j]; k++;
        }
    }
    out[k] = out[1023]; k++;
}
