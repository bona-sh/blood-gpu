// override: REQ_U=9
// override: 20=-12
// override: WX=4
// override: WY=2
// Complex override expressions: no-default overrides, casts, built-ins, 2D workgroup_size
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

override REQ_U: u32;
@id(20) override REQ_I: i32;
override WX: u32 = 1u;
override WY: u32 = 1u;
override ABS_I: i32 = abs(REQ_I);
override CLAMPED: u32 = clamp(REQ_U, 2u, 7u);
override NEG_I: i32 = -REQ_I;
override F_CAST: f32 = f32(REQ_U) * 0.5;
override TOTAL_WG: u32 = WX * WY;

var<workgroup> buf: array<u32, TOTAL_WG>;

@compute @workgroup_size(WX, WY, 1)
fn main(@builtin(local_invocation_index) lidx: u32) {
    buf[lidx] = lidx * REQ_U + CLAMPED;
    workgroupBarrier();
    if (lidx == 0u) {
        out[0] = REQ_U;
        out[1] = bitcast<u32>(REQ_I);
        out[2] = bitcast<u32>(ABS_I);
        out[3] = CLAMPED;
        out[4] = bitcast<u32>(NEG_I);
        out[5] = bitcast<u32>(i32(F_CAST * 4.0));
        out[6] = TOTAL_WG;
        for (var i = 0u; i < TOTAL_WG; i++) {
            out[8u + i] = buf[i];
        }
        out[20] = inp[64u + TOTAL_WG];
    }
}
