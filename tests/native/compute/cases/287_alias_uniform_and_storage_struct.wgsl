alias V4 = vec4<f32>;
alias Arr4 = array<V4, 4>;
struct UBlock {
    a: Arr4,
    b: V4,
}
alias UAlias = UBlock;
@group(0) @binding(2) var<uniform> ubuf: UAlias;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let s = ubuf.a[0] + ubuf.a[3] + ubuf.b;
    output[0] = bitcast<u32>(s.x);
    output[1] = bitcast<u32>(s.y);
    output[2] = bitcast<u32>(s.z);
    output[3] = bitcast<u32>(s.w);
}
