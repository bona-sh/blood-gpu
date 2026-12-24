// Atomics mixed with non-atomic fields inside a storage struct and array of structs
struct Slot {
    tag: u32,
    cnt: atomic<u32>,
    smin: atomic<i32>,
    val: u32,
};

struct OutMixed {
    total: atomic<u32>,
    marker: u32,
    slots: array<Slot, 4>,
    final_vals: array<u32, 16>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: OutMixed;

@compute @workgroup_size(16)
fn main(@builtin(local_invocation_index) lid: u32) {
    if (lid < 4u) {
        out.slots[lid].tag = 0xaa00u + lid;
        atomicStore(&out.slots[lid].smin, 0x7fffffff);
    }
    storageBarrier();

    let bucket = lid & 3u;
    atomicAdd(&out.total, lid + 1u);
    atomicAdd(&out.slots[bucket].cnt, 1u);
    atomicMin(&out.slots[bucket].smin, i32(lid) * -5 + 20);
    storageBarrier();

    if (lid == 0u) {
        out.marker = 0x12345678u;
        out.final_vals[0] = atomicLoad(&out.total);
        for (var i = 0u; i < 4u; i++) {
            out.slots[i].val = out.slots[i].tag + atomicLoad(&out.slots[i].cnt);
            out.final_vals[1u + i * 2u] = atomicLoad(&out.slots[i].cnt);
            out.final_vals[2u + i * 2u] = bitcast<u32>(atomicLoad(&out.slots[i].smin));
        }
        out.final_vals[10] = inp[65];
    }
}
