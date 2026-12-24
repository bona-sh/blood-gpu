// Vector swizzle reads/writes (.xyzw, .rgba), dynamic component writes across address spaces
struct OutVecs {
    sv: vec4<u32>,
    sv3: vec3<i32>,
    words: array<u32, 64>,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: OutVecs;

var<private> pv: vec4<u32> = vec4<u32>(10u, 20u, 30u, 40u);
var<workgroup> wv: vec4<u32>;

@compute @workgroup_size(1)
fn main() {
    var fv = vec4<u32>(1u, 2u, 3u, 4u);
    fv.x = 11u;
    fv.g = 22u;
    fv.z += 30u;
    fv.a *= 5u;

    // Multi-component swizzle reads and re-construction
    let rev = fv.wzyx;
    let dup = fv.xxyy + rev.bgra;
    let sub3 = dup.zyx;

    // Dynamic index write into function, private, workgroup, and storage vectors
    let idx1 = inp[65u]; // 1
    let idx2 = inp[66u]; // 2
    let idx3 = inp[67u]; // 3

    fv[idx1] += 100u;
    pv.b = 333u;
    pv[idx3] -= 5u;
    wv = vec4<u32>(7u, 8u, 9u, 10u);
    wv.r = 77u;
    wv[idx2] *= 3u;

    out.sv = vec4<u32>(100u, 200u, 300u, 400u);
    out.sv.y = 250u;
    out.sv.w += 50u;
    out.sv[idx1] += 1u;

    out.sv3 = vec3<i32>(-10, -20, -30);
    out.sv3.r = -11;
    out.sv3.z *= -2;
    out.sv3[idx1] -= 5;

    var k: u32 = 0u;
    out.words[k] = fv.x; k++; out.words[k] = fv.y; k++; out.words[k] = fv.z; k++; out.words[k] = fv.w; k++;
    out.words[k] = rev.x; k++; out.words[k] = rev.y; k++; out.words[k] = rev.z; k++; out.words[k] = rev.w; k++;
    out.words[k] = dup.x; k++; out.words[k] = dup.y; k++; out.words[k] = dup.z; k++; out.words[k] = dup.w; k++;
    out.words[k] = sub3.x; k++; out.words[k] = sub3.y; k++; out.words[k] = sub3.z; k++;
    out.words[k] = pv.x; k++; out.words[k] = pv.y; k++; out.words[k] = pv.z; k++; out.words[k] = pv.w; k++;
    out.words[k] = wv.x; k++; out.words[k] = wv.y; k++; out.words[k] = wv.z; k++; out.words[k] = wv.w; k++;
}
