// Workgroup atomics packed in a single workgroup struct (tests execution across 64 threads)
struct WgAtomics {
    sum: atomic<u32>,
    umax: atomic<u32>,
    umin: atomic<u32>,
    uxor: atomic<u32>,
    uor: atomic<u32>,
    uand: atomic<u32>,
    imin: atomic<i32>,
    imax: atomic<i32>,
    cas_sum: atomic<u32>,
    hist: array<atomic<u32>, 8>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<workgroup> wg: WgAtomics;

@compute @workgroup_size(64)
fn main(@builtin(local_invocation_index) lid: u32) {
    if (lid == 0u) {
        atomicStore(&wg.umin, 0xffffffffu);
        atomicStore(&wg.uand, 0xffffffffu);
        atomicStore(&wg.imin, 0x7fffffff);
        atomicStore(&wg.imax, -2147483648);
    }
    workgroupBarrier();

    let v = inp[192u + lid];
    let small = inp[64u + lid] + 1u;
    let sval = i32(lid) - 32;

    atomicAdd(&wg.sum, small);
    atomicMax(&wg.umax, v);
    atomicMin(&wg.umin, v);
    atomicXor(&wg.uxor, v);
    atomicOr(&wg.uor, 1u << (lid & 31u));
    atomicAnd(&wg.uand, ~(1u << (lid & 7u)));
    atomicAdd(&wg.hist[v & 7u], 1u);
    atomicMin(&wg.imin, sval * 13);
    atomicMax(&wg.imax, sval * 11);

    let addv = small * small;
    var cur = atomicLoad(&wg.cas_sum);
    loop {
        let res = atomicCompareExchangeWeak(&wg.cas_sum, cur, cur + addv);
        if (res.exchanged) {
            break;
        }
        cur = res.old_value;
    }

    workgroupBarrier();

    if (lid == 0u) {
        out[0] = atomicLoad(&wg.sum);
        out[1] = atomicLoad(&wg.umax);
        out[2] = atomicLoad(&wg.umin);
        out[3] = atomicLoad(&wg.uxor);
        out[4] = atomicLoad(&wg.uor);
        out[5] = atomicLoad(&wg.uand);
        out[6] = bitcast<u32>(atomicLoad(&wg.imin));
        out[7] = bitcast<u32>(atomicLoad(&wg.imax));
        out[8] = atomicLoad(&wg.cas_sum);
        for (var i = 0u; i < 8u; i++) {
            out[9u + i] = atomicLoad(&wg.hist[i]);
        }
    }
}
