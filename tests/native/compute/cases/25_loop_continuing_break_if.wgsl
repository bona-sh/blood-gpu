// Nested loop with continue, continuing, break, and break if
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    var outer_i: u32 = 0u;
    var outer_cont_hits: u32 = 0u;
    var total_acc: u32 = 0u;
    let limit = inp[70u]; // 6

    loop {
        var inner_j: u32 = 0u;
        var inner_cont_hits: u32 = 0u;
        var inner_sum: u32 = 0u;

        loop {
            if (inner_j == 2u) {
                // continue MUST execute inner continuing
                inner_sum += 100u;
                continue;
            }
            if (inner_j == 4u && (outer_i & 1u) == 1u) {
                // break MUST skip inner continuing
                inner_sum += 1000u;
                break;
            }
            inner_sum += outer_i * 10u + inner_j;
            continuing {
                inner_cont_hits += 1u;
                inner_j += 1u;
                break if inner_j >= 5u;
            }
        }

        out[k] = inner_sum; k++;
        out[k] = inner_cont_hits; k++;
        total_acc += inner_sum;

        if (outer_i == 3u) {
            continue;
        }
        total_acc += 7u;

        continuing {
            outer_cont_hits += 1u;
            outer_i += 1u;
            break if outer_i >= limit;
        }
    }

    out[k] = outer_i; k++;
    out[k] = outer_cont_hits; k++;
    out[k] = total_acc; k++;
}
