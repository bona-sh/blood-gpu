// WGSL loop scoping: variables declared in loop body are in scope in continuing block + break if side effects
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> bif_calls: u32 = 0u;

fn check_done(v: u32, lim: u32) -> bool {
    bif_calls += 1u;
    return v >= lim;
}

@compute @workgroup_size(1)
fn main() {
    var i: u32 = 0u;
    var acc: u32 = 0u;
    let lim = inp[70u]; // 6

    loop {
        let next_i = i + 1u;
        var bonus: u32 = i * 10u;
        if (i == 2u) {
            bonus += 500u;
            continue; // next_i and bonus MUST be visible in continuing!
        }
        acc += bonus + 1u;
        continuing {
            acc += bonus;
            i = next_i;
            break if check_done(i, lim);
        }
    }

    // Empty body control flow
    if (inp[1] == 1u) {}
    for (var j = 0u; j < 3u; j++) {}

    out[0] = i;
    out[1] = acc;
    out[2] = bif_calls;
}
