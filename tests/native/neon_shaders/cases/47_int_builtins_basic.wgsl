// Integer arithmetic built-ins: abs (including INT_MIN), clamp, min, max, sign, dot
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    let ivals = array<i32, 6>(
        bitcast<i32>(inp[0]),  // 0
        bitcast<i32>(inp[1]),  // 1
        bitcast<i32>(inp[2]),  // -1
        bitcast<i32>(inp[3]),  // INT_MIN
        bitcast<i32>(inp[4]),  // INT_MAX
        bitcast<i32>(inp[18]), // -7
    );
    let uvals = array<u32, 4>(inp[0], inp[1], inp[3], inp[2]);

    for (var i = 0u; i < 6u; i++) {
        out[k] = bitcast<u32>(abs(ivals[i])); k++;
        out[k] = bitcast<u32>(sign(ivals[i])); k++;
        out[k] = bitcast<u32>(clamp(ivals[i], -5, 5)); k++;
    }
    for (var i = 0u; i < 4u; i++) {
        out[k] = abs(uvals[i]); k++;
        out[k] = clamp(uvals[i], 10u, 0x80000010u); k++;
    }

    // Signed vs unsigned min/max on values with high bit set
    out[k] = bitcast<u32>(min(bitcast<i32>(inp[3]), bitcast<i32>(inp[4]))); k++;
    out[k] = bitcast<u32>(max(bitcast<i32>(inp[3]), bitcast<i32>(inp[4]))); k++;
    out[k] = min(inp[3], inp[4]); k++;
    out[k] = max(inp[3], inp[4]); k++;

    // Vector forms + integer dot
    let va = vec4<i32>(bitcast<i32>(inp[3]), -10, 0, 15);
    let vb = vec4<i32>(1, -20, 5, -3);
    let vabs = abs(va);
    let vsgn = sign(va);
    let vcl = clamp(va, vec4<i32>(-15), vec4<i32>(10));
    out[k] = bitcast<u32>(vabs.x); k++; out[k] = bitcast<u32>(vabs.y); k++;
    out[k] = bitcast<u32>(vsgn.x); k++; out[k] = bitcast<u32>(vsgn.z); k++;
    out[k] = bitcast<u32>(vcl.x); k++; out[k] = bitcast<u32>(vcl.w); k++;
    out[k] = bitcast<u32>(dot(vec3<i32>(-3, 4, -5), vec3<i32>(7, -2, 6))); k++;
    out[k] = dot(vec4<u32>(2u, 3u, 5u, 7u), vec4<u32>(11u, 13u, 17u, 19u)); k++;
    out[k] = bitcast<u32>(min(va, vb).y); k++;
    out[k] = bitcast<u32>(max(va, vb).x); k++;
}
