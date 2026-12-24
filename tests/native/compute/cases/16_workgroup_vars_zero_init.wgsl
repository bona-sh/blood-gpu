// Workgroup variables are guaranteed zero-initialized at workgroup start
struct WgItem {
    a: u32,
    b: vec3<u32>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<workgroup> wg_scalar: u32;
var<workgroup> wg_arr: array<u32, 32>;
var<workgroup> wg_items: array<WgItem, 8>;

@compute @workgroup_size(32)
fn main(@builtin(local_invocation_index) lid: u32) {
    // Check that everything starts as zero before any write
    let z0 = wg_scalar + wg_arr[lid] + wg_items[lid & 7u].a + wg_items[lid & 7u].b.y;
    workgroupBarrier();

    wg_arr[lid] = z0 + inp[64u + lid] * 3u + 1u;
    if (lid < 8u) {
        wg_items[lid] = WgItem(lid + 10u, vec3<u32>(lid, lid * 2u, lid * 3u));
    }
    if (lid == 0u) {
        wg_scalar = 0x1234u;
    }
    workgroupBarrier();

    // Parallel reduction on wg_arr
    var stride: u32 = 16u;
    while (stride > 0u) {
        if (lid < stride) {
            wg_arr[lid] += wg_arr[lid + stride];
        }
        workgroupBarrier();
        stride >>= 1u;
    }

    if (lid == 0u) {
        out[0] = z0;
        out[1] = wg_scalar;
        out[2] = wg_arr[0];
        for (var i = 0u; i < 8u; i++) {
            out[3u + i] = wg_items[i].a + wg_items[i].b.x + wg_items[i].b.y + wg_items[i].b.z;
        }
    }
}
