// Early return from deeply nested loops, switches, and branches
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> side_log: u32 = 0u;

fn find_pair(goal: u32) -> u32 {
    for (var i = 0u; i < 16u; i++) {
        var j: u32 = 0u;
        loop {
            side_log += 1u;
            let prod = (i + 1u) * (j + 1u);
            switch (prod) {
                case 12u: {
                    if (goal == 12u) {
                        return i * 100u + j;
                    }
                }
                case 35u: {
                    if (goal == 35u) {
                        return i * 100u + j + 1000u;
                    }
                }
                default: {
                    if (prod == goal) {
                        return i * 100u + j + 2000u;
                    }
                }
            }
            continuing {
                j += 1u;
                break if j >= 16u;
            }
        }
    }
    return 0xffffffffu;
}

fn write_until_threshold(base: u32, thresh: u32) {
    for (var i = 0u; i < 16u; i++) {
        let v = inp[64u + i] * 3u;
        out[base + i] = v + 1u;
        if (v >= thresh) {
            out[base + 16u] = i;
            return;
        }
    }
    out[base + 16u] = 99u;
}

@compute @workgroup_size(1)
fn main() {
    out[0] = find_pair(12u);
    out[1] = side_log;
    out[2] = find_pair(35u);
    out[3] = side_log;
    out[4] = find_pair(49u);
    out[5] = side_log;
    out[6] = find_pair(999u);
    out[7] = side_log;

    write_until_threshold(10u, 15u);
    write_until_threshold(30u, 1000u);

    // Early return directly from main inside a loop
    for (var i = 0u; i < 8u; i++) {
        out[50u + i] = i + 100u;
        if (i == inp[68u]) { // 4
            out[60] = 0xabcdefu;
            return;
        }
    }
    out[61] = 0xdead0000u; // must not be reached
}
