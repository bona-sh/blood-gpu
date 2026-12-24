// dispatch: 3 2 1
// All 5 compute stage built-in inputs across a 3x2x1 dispatch of 4x2x1 workgroups
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(4, 2, 1)
fn main(
    @builtin(global_invocation_id) gid: vec3<u32>,
    @builtin(local_invocation_id) lid: vec3<u32>,
    @builtin(local_invocation_index) lidx: u32,
    @builtin(workgroup_id) wid: vec3<u32>,
    @builtin(num_workgroups) nwg: vec3<u32>,
) {
    let linear_wg = wid.y * nwg.x + wid.x;
    let slot = (linear_wg * 8u + lidx) * 2u;

    let packed_id = (gid.x & 0xffu)
                  | ((gid.y & 0xffu) << 8u)
                  | ((lid.x & 0xfu) << 16u)
                  | ((lid.y & 0xfu) << 20u)
                  | ((lidx & 0xffu) << 24u);
    let packed_wg = (wid.x & 0xffu)
                  | ((wid.y & 0xffu) << 8u)
                  | ((nwg.x & 0xffu) << 16u)
                  | ((nwg.y & 0xffu) << 24u);

    out[slot] = packed_id ^ (inp[64u + (slot & 63u)]);
    out[slot + 1u] = packed_wg;
}
