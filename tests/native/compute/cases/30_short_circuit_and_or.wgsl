// Short-circuit && and || must NOT evaluate RHS side effects when LHS decides result
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> calls: u32 = 0u;
var<private> trace: u32 = 0u;

fn check_nz(tag: u32, val: u32) -> bool {
    calls += 1u;
    trace = trace * 17u + tag;
    return val != 0u;
}

@compute @workgroup_size(1)
fn main() {
    let f_val = inp[0]; // 0 -> false
    let t_val = inp[1]; // 1 -> true
    var k: u32 = 0u;

    // false && RHS -> RHS must NOT run
    let r0 = check_nz(1u, f_val) && check_nz(2u, t_val);
    out[k] = select(0u, 1u, r0); k++;
    out[k] = calls; k++;
    out[k] = trace; k++;

    // true && RHS -> RHS MUST run
    let r1 = check_nz(3u, t_val) && check_nz(4u, f_val);
    out[k] = select(0u, 1u, r1); k++;
    out[k] = calls; k++;
    out[k] = trace; k++;

    // true || RHS -> RHS must NOT run
    let r2 = check_nz(5u, t_val) || check_nz(6u, f_val);
    out[k] = select(0u, 1u, r2); k++;
    out[k] = calls; k++;
    out[k] = trace; k++;

    // false || RHS -> RHS MUST run
    let r3 = check_nz(7u, f_val) || check_nz(8u, t_val);
    out[k] = select(0u, 1u, r3); k++;
    out[k] = calls; k++;
    out[k] = trace; k++;

    // Nested combination: (true && false) || (true && true)
    let r4 = (check_nz(9u, t_val) && check_nz(10u, f_val)) || (check_nz(11u, t_val) && check_nz(12u, t_val));
    out[k] = select(0u, 1u, r4); k++;
    out[k] = calls; k++;
    out[k] = trace; k++;

    // Short-circuit inside while condition and loop break if
    var n: u32 = 0u;
    while (n < 3u && check_nz(13u + n, t_val)) {
        n += 1u;
    }
    out[k] = n; k++;
    out[k] = calls; k++;
    out[k] = trace; k++;

    var m: u32 = 0u;
    loop {
        m += 1u;
        continuing {
            break if (m >= 2u) || check_nz(20u + m, f_val);
        }
    }
    out[k] = m; k++;
    out[k] = calls; k++;
    out[k] = trace; k++;
}
