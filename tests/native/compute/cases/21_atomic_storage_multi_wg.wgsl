// dispatch: 4 1 1
// Multi-workgroup commutative storage atomics across 64 global invocations
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<atomic<u32>>;

@compute @workgroup_size(16)
fn main(@builtin(global_invocation_id) gid: vec3<u32>) {
    let idx = gid.x;
    let val = inp[192u + (idx & 63u)];
    let weight = (idx + 1u) * 3u;

    // Out buffer starts zero-initialized; all ops here are commutative across workgroups
    atomicAdd(&out[0], weight);
    atomicMax(&out[1], val);
    atomicXor(&out[2], val);
    atomicOr(&out[3], 1u << (idx & 31u));
    atomicAdd(&out[4u + (val & 7u)], 1u);

    // CAS-loop accumulation into out[12]
    var cur = atomicLoad(&out[12]);
    loop {
        let r = atomicCompareExchangeWeak(&out[12], cur, cur + (idx + 1u));
        if (r.exchanged) {
            break;
        }
        cur = r.old_value;
    }

    // Per-invocation unique write
    atomicStore(&out[16u + idx], val ^ weight);
}
