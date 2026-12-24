// Mixed vector-scalar integer division & remainder with 0 and INT_MIN / -1
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    let u0 = inp[0]; // 0
    let u3 = inp[6]; // 3
    let i0 = bitcast<i32>(inp[0]); // 0
    let im1 = bitcast<i32>(inp[2]); // -1
    let imin = bitcast<i32>(inp[3]); // INT_MIN

    let vu = vec4<u32>(10u, 0u, inp[2], inp[3]);
    let vu_div0 = vu / u0;
    let vu_rem0 = vu % u0;
    let s_div_vu = 100u / vec4<u32>(u0, u3, inp[5], u0);
    let s_rem_vu = 100u % vec4<u32>(u0, u3, inp[5], u0);

    let vi = vec4<i32>(imin, -7, 7, 0);
    let vi_div0 = vi / i0;
    let vi_rem0 = vi % i0;
    let vi_divm1 = vi / im1;
    let vi_remm1 = vi % im1;
    let min_div_v = imin / vec4<i32>(im1, i0, 2, -2);
    let min_rem_v = imin % vec4<i32>(im1, i0, 3, -3);

    // Compound vector /= scalar and %= scalar
    var cvi = vec2<i32>(imin, -15);
    cvi /= im1;
    var cvi2 = vec2<i32>(imin, -15);
    cvi2 %= im1;
    var cvu = vec2<u32>(77u, 88u);
    cvu /= u0;
    var cvu2 = vec2<u32>(77u, 88u);
    cvu2 %= u0;

    out[k] = vu_div0.x; k++; out[k] = vu_div0.y; k++; out[k] = vu_div0.z; k++; out[k] = vu_div0.w; k++;
    out[k] = vu_rem0.x; k++; out[k] = vu_rem0.y; k++; out[k] = vu_rem0.z; k++; out[k] = vu_rem0.w; k++;
    out[k] = s_div_vu.x; k++; out[k] = s_div_vu.y; k++; out[k] = s_div_vu.z; k++; out[k] = s_div_vu.w; k++;
    out[k] = s_rem_vu.x; k++; out[k] = s_rem_vu.y; k++; out[k] = s_rem_vu.z; k++; out[k] = s_rem_vu.w; k++;

    out[k] = bitcast<u32>(vi_div0.x); k++; out[k] = bitcast<u32>(vi_div0.y); k++;
    out[k] = bitcast<u32>(vi_rem0.x); k++; out[k] = bitcast<u32>(vi_rem0.y); k++;
    out[k] = bitcast<u32>(vi_divm1.x); k++; out[k] = bitcast<u32>(vi_divm1.y); k++;
    out[k] = bitcast<u32>(vi_remm1.x); k++; out[k] = bitcast<u32>(vi_remm1.y); k++;
    out[k] = bitcast<u32>(min_div_v.x); k++; out[k] = bitcast<u32>(min_div_v.y); k++;
    out[k] = bitcast<u32>(min_div_v.z); k++; out[k] = bitcast<u32>(min_div_v.w); k++;
    out[k] = bitcast<u32>(min_rem_v.x); k++; out[k] = bitcast<u32>(min_rem_v.y); k++;
    out[k] = bitcast<u32>(min_rem_v.z); k++; out[k] = bitcast<u32>(min_rem_v.w); k++;

    out[k] = bitcast<u32>(cvi.x); k++; out[k] = bitcast<u32>(cvi.y); k++;
    out[k] = bitcast<u32>(cvi2.x); k++; out[k] = bitcast<u32>(cvi2.y); k++;
    out[k] = cvu.x; k++; out[k] = cvu.y; k++;
    out[k] = cvu2.x; k++; out[k] = cvu2.y; k++;
}
