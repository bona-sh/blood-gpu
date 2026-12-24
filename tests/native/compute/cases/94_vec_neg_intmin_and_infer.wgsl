// Vector unary negation with INT_MIN (wrapping) + inferred var/let concretization
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let imin = bitcast<i32>(inp[3]);
    let imax = bitcast<i32>(inp[4]);
    let im1 = bitcast<i32>(inp[2]);

    let v2 = -vec2<i32>(imin, im1);
    let v3 = -vec3<i32>(imin, imax, 0);
    let v4 = -vec4<i32>(imin, -42, 42, im1);

    // Abstract-int inferred vars default to i32
    var inferred_i = 100;
    inferred_i = inferred_i - 250;
    var inferred_f = 3.5;
    inferred_f = inferred_f * -2.0;
    var inferred_v = vec3(1, -2, 3);
    inferred_v = -inferred_v;

    var k: u32 = 0u;
    out[k] = bitcast<u32>(v2.x); k++; out[k] = bitcast<u32>(v2.y); k++;
    out[k] = bitcast<u32>(v3.x); k++; out[k] = bitcast<u32>(v3.y); k++; out[k] = bitcast<u32>(v3.z); k++;
    out[k] = bitcast<u32>(v4.x); k++; out[k] = bitcast<u32>(v4.y); k++;
    out[k] = bitcast<u32>(v4.z); k++; out[k] = bitcast<u32>(v4.w); k++;
    out[k] = bitcast<u32>(inferred_i); k++;
    out[k] = bitcast<u32>(i32(inferred_f * 4.0)); k++;
    out[k] = bitcast<u32>(inferred_v.x); k++;
    out[k] = bitcast<u32>(inferred_v.y); k++;
    out[k] = bitcast<u32>(inferred_v.z); k++;
}
