// storageBarrier coordinating read-after-write between threads in a workgroup
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(32)
fn main(@builtin(local_invocation_index) lid: u32) {
    // Stage 1: each thread writes its own storage slot
    out[lid] = inp[192u + lid] ^ (lid * 0x01010101u);
    storageBarrier();

    // Stage 2: read rotated neighbor from storage and write to second region
    let a = out[(lid + 7u) & 31u];
    let b = out[(lid + 19u) & 31u];
    out[32u + lid] = (a + b) ^ (lid + 1u);
    storageBarrier();

    // Stage 3: read from stage 2 and write to third region
    let c = out[32u + ((lid + 13u) & 31u)];
    out[64u + lid] = c + out[lid];
}
