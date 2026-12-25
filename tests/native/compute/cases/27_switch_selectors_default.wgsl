// Switch on u32 and i32: multi-selector, default placement, empty case (no fallthrough)
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

fn classify_u(v: u32) -> u32 {
    var r: u32 = 999u;
    switch (v) {
        default: {
            r = 800u + (v & 15u);
        }
        case 0u: {
            // Empty body: must NOT fall through into case 1u, 3u!
        }
        case 1u, 3u, 5u: {
            r = v * 10u + 1u;
        }
        case 2u, 4u: {
            r = v * 10u + 2u;
            if (v == 4u) {
                break;
            }
            r += 50u;
        }
    }
    return r;
}

fn classify_i(v: i32) -> i32 {
    switch (v) {
        case -2147483648: {
            return -1000;
        }
        case -7, -3, -1: {
            return v * 100;
        }
        case 0, default: {
            return v + 77;
        }
        case 1, 2: {
            return v * 10;
        }
        case 2147483647: {
            return 1000;
        }
    }
}

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    for (var i = 0u; i < 8u; i++) {
        out[k] = classify_u(inp[64u + i]); k++;
    }
    let itests = array<i32, 10>(
        bitcast<i32>(inp[3]),   // INT_MIN
        bitcast<i32>(inp[18]),  // -7
        bitcast<i32>(inp[17]),  // -3
        bitcast<i32>(inp[2]),   // -1
        bitcast<i32>(inp[0]),   // 0
        bitcast<i32>(inp[1]),   // 1
        bitcast<i32>(inp[5]),   // 2
        bitcast<i32>(inp[8]),   // 7 -> default
        bitcast<i32>(inp[4]),   // INT_MAX
        -42,                    // default
    );
    for (var i = 0u; i < 10u; i++) {
        out[k] = bitcast<u32>(classify_i(itests[i])); k++;
    }
}
