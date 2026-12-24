// Pipeline-overridable constants with defaults, derived override expressions, workgroup size
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

override FLAG: bool = true;
override BASE_U: u32 = 7u;
override BASE_I: i32 = -5;
override BASE_F: f32 = 2.5;
override WG_X: u32 = 4u;
override DERIVED_U: u32 = BASE_U * 3u + 2u;
override ARR_LEN: u32 = WG_X * 2u;

var<workgroup> wg_ovr: array<u32, ARR_LEN>;

@compute @workgroup_size(WG_X)
fn main(@builtin(local_invocation_index) lid: u32) {
    wg_ovr[lid] = BASE_U + lid * 10u;
    wg_ovr[lid + WG_X] = DERIVED_U + lid;
    workgroupBarrier();

    if (lid == 0u) {
        var k: u32 = 0u;
        out[k] = select(0u, 1u, FLAG); k++;
        out[k] = BASE_U; k++;
        out[k] = bitcast<u32>(BASE_I); k++;
        out[k] = bitcast<u32>(i32(BASE_F * 4.0)); k++;
        out[k] = DERIVED_U; k++;
        out[k] = ARR_LEN; k++;
        for (var i = 0u; i < ARR_LEN; i++) {
            out[k] = wg_ovr[i]; k++;
        }
        out[k] = inp[64u + BASE_U]; k++;
    }
}
