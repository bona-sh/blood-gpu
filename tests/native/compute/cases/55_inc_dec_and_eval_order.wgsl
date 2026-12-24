// ++ / -- statements with side-effecting LHS, pointer deref, and left-to-right arg eval order
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> step_n: u32 = 0u;
var<private> order_log: u32 = 0u;

fn idx_once(i: u32) -> u32 {
    step_n += 1u;
    return i;
}

fn bump(tag: u32) -> u32 {
    step_n += 1u;
    order_log = order_log * 10u + tag;
    return step_n * 100u + tag;
}

fn combine3(a: u32, b: u32, c: u32) -> u32 {
    return a * 3u + b * 5u + c * 7u;
}

fn inc_ptr(p: ptr<function, i32>) {
    (*p)++;
    (*p)++;
}

@compute @workgroup_size(1)
fn main() {
    var arr = array<u32, 4>(10u, 20u, 30u, 40u);
    arr[idx_once(inp[65u])]++;
    arr[idx_once(inp[66u])]--;

    // Wraparound on u32/i32 ++ and --
    var u_wrap: u32 = inp[2]; // 0xffffffff
    u_wrap++;
    var u_zero: u32 = inp[0]; // 0
    u_zero--;
    var i_max: i32 = bitcast<i32>(inp[4]); // INT_MAX
    i_max++;
    var i_min: i32 = bitcast<i32>(inp[3]); // INT_MIN
    i_min--;

    var x: i32 = -5;
    inc_ptr(&x);

    var v = vec3<u32>(1u, 2u, 3u);
    v.y++;
    v.z--;

    // Left-to-right argument evaluation order
    let c = combine3(bump(1u), bump(2u), bump(3u));

    var k: u32 = 0u;
    for (var i = 0u; i < 4u; i++) { out[k] = arr[i]; k++; }
    out[k] = u_wrap; k++;
    out[k] = u_zero; k++;
    out[k] = bitcast<u32>(i_max); k++;
    out[k] = bitcast<u32>(i_min); k++;
    out[k] = bitcast<u32>(x); k++;
    out[k] = v.x; k++; out[k] = v.y; k++; out[k] = v.z; k++;
    out[k] = c; k++;
    out[k] = step_n; k++;
    out[k] = order_log; k++;
}
