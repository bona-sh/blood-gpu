// dispatch: 2 1 1
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
struct Inner { v: vec3<u32>, x: u32 }
struct Outer { a: u32, @align(16) b: array<Inner, 2>, c: vec2<u32> }
var<workgroup> wg: array<Outer, 2>;

@compute @workgroup_size(4)
fn main(@builtin(workgroup_id) wid: vec3<u32>, @builtin(local_invocation_index) lid: u32) {
    if (lid == 3u) {
        var sum = 0u;
        for (var i = 0u; i < 2u; i++) {
            sum += wg[i].a + wg[i].b[0].v.x + wg[i].b[0].x + wg[i].b[1].v.z + wg[i].c.y;
        }
        output[wid.x] = sum + 7u;
    }
    workgroupBarrier();
    if (lid == 0u) {
        wg[0].a = 99u;
        wg[1].b[1].v = vec3<u32>(88u);
    }
}
