struct P {
    v: vec3<u32>,
    w: u32,
}
@group(0) @binding(0) var<storage, read> src: array<P>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let neg = bitcast<i32>(src[0].v.z); // -1 from input[2]
    let big = src[0].v.z;
    output[0] = src[0].v[big];
    output[1] = src[0].v[neg];
    var lv = vec4<u32>(10u, 20u, 30u, 40u);
    lv[big] = 77u;
    output[2] = lv.x; output[3] = lv.w;
    let pv = src[0];
    output[4] = pv.v[big];
    output[5] = pv.v[neg];
}
