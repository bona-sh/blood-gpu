// workgroupUniformLoad on scalar, vector, and struct workgroup variables
struct SharedInfo {
    a: u32,
    b: vec2<u32>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<workgroup> wg_u: u32;
var<workgroup> wg_v: vec4<u32>;
var<workgroup> wg_s: SharedInfo;

@compute @workgroup_size(16)
fn main(@builtin(local_invocation_index) lid: u32) {
    if (lid == 0u) {
        wg_u = inp[20];
        wg_v = vec4<u32>(inp[65], inp[66], inp[67], inp[68]);
        wg_s = SharedInfo(0x55aa0011u, vec2<u32>(inp[21], inp[22]));
    }
    let u = workgroupUniformLoad(&wg_u);
    let v = workgroupUniformLoad(&wg_v);
    let s = workgroupUniformLoad(&wg_s);

    out[lid] = u ^ (v.x + v.y * 2u + v.z * 3u + v.w * 4u) ^ s.a ^ (s.b.x + lid);
}
