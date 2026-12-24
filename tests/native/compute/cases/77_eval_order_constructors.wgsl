// Expression evaluation order with side effects in binary ops, constructors, and assignments
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

struct Triple {
    a: u32,
    b: u32,
    c: u32,
};

var<private> seq: u32 = 0u;
var<private> hist: u32 = 1u;

fn tap(tag: u32) -> u32 {
    seq += 1u;
    hist = hist * 13u + tag;
    return seq * 10u + tag;
}

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;

    // Binary op left-to-right evaluation
    let r_bin = tap(1u) + tap(2u) * tap(3u) - tap(4u);
    out[k] = r_bin; k++;
    out[k] = hist; k++;

    // Vector constructor left-to-right
    let v = vec4<u32>(tap(5u), tap(6u), tap(7u), tap(8u));
    out[k] = v.x; k++; out[k] = v.y; k++; out[k] = v.z; k++; out[k] = v.w; k++;
    out[k] = hist; k++;

    // Array constructor left-to-right
    let arr_c = array<u32, 3>(tap(9u), tap(10u), tap(11u));
    out[k] = arr_c[0]; k++; out[k] = arr_c[1]; k++; out[k] = arr_c[2]; k++;
    out[k] = hist; k++;

    // Struct constructor left-to-right
    let st = Triple(tap(12u), tap(13u), tap(14u));
    out[k] = st.a; k++; out[k] = st.b; k++; out[k] = st.c; k++;
    out[k] = hist; k++;

    // LHS index evaluated before RHS value in assignment
    var dst = array<u32, 4>(0u, 0u, 0u, 0u);
    dst[tap(15u) & 3u] = tap(16u);
    for (var i = 0u; i < 4u; i++) { out[k] = dst[i]; k++; }
    out[k] = seq; k++;
    out[k] = hist + inp[0]; k++;
}
