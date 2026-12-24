// Pointers in function and private address spaces passed across nested helpers
struct Pair {
    lo: u32,
    hi: u32,
};

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> g_acc: u32 = 7u;
var<private> g_vec: vec4<u32> = vec4<u32>(1u, 2u, 3u, 4u);

fn inc_priv(p: ptr<private, u32>, d: u32) {
    *p = (*p) * 3u + d;
}

fn swap_u32(a: ptr<function, u32>, b: ptr<function, u32>) {
    let t = *a;
    *a = *b;
    *b = t;
}

fn bump_elem(p: ptr<function, u32>, delta: u32) {
    *p = (*p) * 2u + delta;
}

fn forward_bump(arr: ptr<function, array<u32, 6>>, i: u32, j: u32) {
    let t = (*arr)[i];
    (*arr)[i] = (*arr)[j];
    (*arr)[j] = t;
    bump_elem(&(*arr)[i], 5u);
}

fn scale_vec(v: ptr<function, vec4<u32>>, m: u32) {
    (*v).x *= m;
    (*v).z += m;
}

fn flip_pair(p: ptr<function, Pair>) {
    let t = (*p).lo;
    (*p).lo = (*p).hi + 1u;
    (*p).hi = t + 2u;
}

fn bump_priv_vec(v: ptr<private, vec4<u32>>, idx: u32) {
    (*v)[idx] += 100u;
}

@compute @workgroup_size(1)
fn main() {
    var arr = array<u32, 6>(11u, 22u, 33u, 44u, 55u, 66u);
    forward_bump(&arr, inp[65u], inp[68u]); // swap 1 and 4, bump [1]
    forward_bump(&arr, 0u, 5u);

    var a_val: u32 = 101u;
    var b_val: u32 = 202u;
    swap_u32(&a_val, &b_val);

    var v = vec4<u32>(2u, 3u, 4u, 5u);
    scale_vec(&v, inp[67u]); // *3 / +3

    var pr = Pair(100u, 200u);
    flip_pair(&pr);

    inc_priv(&g_acc, inp[69u]); // +5
    inc_priv(&g_acc, 2u);
    bump_priv_vec(&g_vec, inp[66u]); // idx 2

    var k: u32 = 0u;
    for (var i = 0u; i < 6u; i++) { out[k] = arr[i]; k++; }
    out[k] = a_val; k++; out[k] = b_val; k++;
    out[k] = v.x; k++; out[k] = v.y; k++; out[k] = v.z; k++; out[k] = v.w; k++;
    out[k] = pr.lo; k++; out[k] = pr.hi; k++;
    out[k] = g_acc; k++;
    out[k] = g_vec.x; k++; out[k] = g_vec.y; k++; out[k] = g_vec.z; k++; out[k] = g_vec.w; k++;
}
