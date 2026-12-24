// Out-of-range indexing on fixed arrays (function/private/workgroup), vectors, and matrices (clamped)
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> parr: array<u32, 4> = array<u32, 4>(101u, 202u, 303u, 404u);
var<workgroup> warr: array<u32, 4>;

@compute @workgroup_size(1)
fn main() {
    warr[0] = 1001u;
    warr[1] = 2002u;
    warr[2] = 3003u;
    warr[3] = 4004u;

    var farr = array<u32, 4>(11u, 22u, 33u, 44u);
    var v = vec4<u32>(10u, 20u, 30u, 40u);
    var m = mat2x3<f32>(vec3<f32>(1.0, 2.0, 3.0), vec3<f32>(4.0, 5.0, 6.0));

    let hi_u = inp[74u];          // 10 (out of bounds for len 4)
    let huge_u = inp[2];          // 0xffffffff
    let neg_i = bitcast<i32>(inp[2]); // -1
    let min_i = bitcast<i32>(inp[3]); // INT_MIN

    var k: u32 = 0u;
    // Out-of-range reads (official wgpu-native clamps to [0, len-1])
    out[k] = farr[hi_u]; k++;
    out[k] = farr[huge_u]; k++;
    out[k] = farr[neg_i]; k++;
    out[k] = farr[min_i]; k++;

    out[k] = parr[hi_u]; k++;
    out[k] = parr[neg_i]; k++;

    out[k] = warr[hi_u]; k++;
    out[k] = warr[neg_i]; k++;

    out[k] = v[hi_u]; k++;
    out[k] = v[huge_u]; k++;
    out[k] = v[neg_i]; k++;

    out[k] = bitcast<u32>(i32(m[hi_u][hi_u])); k++;
    out[k] = bitcast<u32>(i32(m[neg_i][neg_i])); k++;

    // Out-of-range writes (clamped to last element or 0)
    farr[hi_u] = 999u;
    parr[huge_u] = 888u;
    warr[hi_u] = 777u;
    v[hi_u] = 666u;

    for (var i = 0u; i < 4u; i++) { out[k] = farr[i]; k++; }
    for (var i = 0u; i < 4u; i++) { out[k] = parr[i]; k++; }
    for (var i = 0u; i < 4u; i++) { out[k] = warr[i]; k++; }
    out[k] = v.x; k++; out[k] = v.y; k++; out[k] = v.z; k++; out[k] = v.w; k++;
}
