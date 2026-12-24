// Workgroup atomics (u32 and i32) across 64 threads with workgroupBarrier
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<workgroup> wg_sum: atomic<u32>;
var<workgroup> wg_max: atomic<u32>;
var<workgroup> wg_min: atomic<u32>;
var<workgroup> wg_xor: atomic<u32>;
var<workgroup> wg_or: atomic<u32>;
var<workgroup> wg_and: atomic<u32>;
var<workgroup> wg_hist: array<atomic<u32>, 8>;
var<workgroup> wg_imin: atomic<i32>;
var<workgroup> wg_imax: atomic<i32>;
var<workgroup> wg_cas_sum: atomic<u32>;

@compute @workgroup_size(64)
fn main(@builtin(local_invocation_index) lid: u32) {
    if (lid == 0u) {
        atomicStore(&wg_min, 0xffffffffu);
        atomicStore(&wg_and, 0xffffffffu);
        atomicStore(&wg_imin, 0x7fffffff);
        atomicStore(&wg_imax, -2147483648);
    }
    workgroupBarrier();

    let v = inp[192u + lid];
    let small = inp[64u + lid] + 1u;
    let sval = i32(lid) - 32;

    atomicAdd(&wg_sum, small);
    atomicMax(&wg_max, v);
    atomicMin(&wg_min, v);
    atomicXor(&wg_xor, v);
    atomicOr(&wg_or, 1u << (lid & 31u));
    atomicAnd(&wg_and, ~(1u << (lid & 7u)));
    atomicAdd(&wg_hist[v & 7u], 1u);
    atomicMin(&wg_imin, sval * 13);
    atomicMax(&wg_imax, sval * 11);

    // CAS loop to add small^2
    let addv = small * small;
    var cur = atomicLoad(&wg_cas_sum);
    loop {
        let res = atomicCompareExchangeWeak(&wg_cas_sum, cur, cur + addv);
        if (res.exchanged) {
            break;
        }
        cur = res.old_value;
    }

    workgroupBarrier();

    if (lid == 0u) {
        out[0] = atomicLoad(&wg_sum);
        out[1] = atomicLoad(&wg_max);
        out[2] = atomicLoad(&wg_min);
        out[3] = atomicLoad(&wg_xor);
        out[4] = atomicLoad(&wg_or);
        out[5] = atomicLoad(&wg_and);
        out[6] = bitcast<u32>(atomicLoad(&wg_imin));
        out[7] = bitcast<u32>(atomicLoad(&wg_imax));
        out[8] = atomicLoad(&wg_cas_sum);
        for (var i = 0u; i < 8u; i++) {
            out[9u + i] = atomicLoad(&wg_hist[i]);
        }
    }
}
