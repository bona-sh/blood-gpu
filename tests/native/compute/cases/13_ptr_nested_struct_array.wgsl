// Pointers to fixed-size function/private structs & arrays passed across multi-level helpers
struct Bucket {
    items: array<u32, 4>,
    sum: u32,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> p_buckets: array<Bucket, 3>;

fn accumulate_bucket(b: ptr<private, Bucket>, scale: u32) {
    var s: u32 = 0u;
    for (var i = 0u; i < 4u; i++) {
        (*b).items[i] *= scale;
        s += (*b).items[i];
    }
    (*b).sum = s;
}

fn fill_local_and_sum(b: ptr<function, Bucket>, base: u32) -> u32 {
    var s: u32 = 0u;
    for (var i = 0u; i < 4u; i++) {
        let v = inp[64u + base + i] + 1u;
        (*b).items[i] = v;
        s += v * (i + 1u);
    }
    (*b).sum = s;
    return s;
}

fn patch_elem(p: ptr<function, u32>, x: u32) {
    *p = (*p) ^ x;
}

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 3u; i++) {
        for (var j = 0u; j < 4u; j++) {
            p_buckets[i].items[j] = inp[64u + i * 4u + j] + 2u;
        }
        accumulate_bucket(&p_buckets[i], i + 2u);
    }

    var local_b: Bucket;
    let s = fill_local_and_sum(&local_b, inp[68u]); // base = 4
    patch_elem(&local_b.items[inp[66u]], 0x55u);
    patch_elem(&local_b.sum, 0xffu);

    var k: u32 = 0u;
    for (var i = 0u; i < 3u; i++) {
        for (var j = 0u; j < 4u; j++) {
            out[k] = p_buckets[i].items[j]; k++;
        }
        out[k] = p_buckets[i].sum; k++;
    }
    for (var j = 0u; j < 4u; j++) {
        out[k] = local_b.items[j]; k++;
    }
    out[k] = local_b.sum; k++;
    out[k] = s; k++;
}
