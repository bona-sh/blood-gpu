// Nested for and while loops with continue and break semantics
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    var acc: u32 = 0u;
    let n = inp[72u]; // 8

    for (var i: u32 = 0u; i < n; i += 1u) {
        if (i == 2u || i == 5u) {
            acc += 1000u;
            continue; // must still run i += 1u
        }
        var j: u32 = 0u;
        var wsum: u32 = 0u;
        while (j < 10u) {
            j += 1u;
            if ((j % 3u) == 0u) {
                continue;
            }
            if (j > i + 2u) {
                break;
            }
            wsum += i * 10u + j;
        }
        out[k] = wsum; k++;
        out[k] = j; k++;
        acc += wsum;
        if (i == 6u) {
            break; // must NOT run i += 1u
        }
    }

    // For-loop with empty init / update clauses
    var m: u32 = inp[68u]; // 4
    var fsum: u32 = 0u;
    for (; m > 0u; ) {
        m -= 1u;
        if (m == 2u) {
            continue;
        }
        fsum = fsum * 10u + (m + 1u);
    }

    out[k] = acc; k++;
    out[k] = fsum; k++;
    out[k] = m; k++;
}
