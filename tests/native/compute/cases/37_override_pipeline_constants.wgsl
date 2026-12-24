// override: USE_ALT=1
// override: 10=13
// override: 11=-9
// override: SCALE=3.5
// override: WG_N=8
// Pipeline constants supplied at pipeline creation by name and by @id(N)
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

override USE_ALT: bool = false;
@id(10) override K_U: u32 = 1u;
@id(11) override K_I: i32 = 2;
override SCALE: f32 = 1.0;
override WG_N: u32 = 2u;
override COMBO: u32 = K_U * 4u + WG_N;

var<workgroup> shared_vals: array<u32, WG_N>;

@compute @workgroup_size(WG_N)
fn main(@builtin(local_invocation_index) lid: u32) {
    let base = select(100u, 200u, USE_ALT);
    shared_vals[lid] = base + lid * K_U;
    workgroupBarrier();

    if (lid == 0u) {
        var sum: u32 = 0u;
        for (var i = 0u; i < WG_N; i++) {
            sum += shared_vals[i];
            out[i] = shared_vals[i];
        }
        out[10] = sum;
        out[11] = K_U;
        out[12] = bitcast<u32>(K_I);
        out[13] = bitcast<u32>(i32(SCALE * 8.0));
        out[14] = COMBO;
        out[15] = inp[64u + WG_N];
    }
}
