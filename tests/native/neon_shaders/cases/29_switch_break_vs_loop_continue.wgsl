// Switch inside loop: break exits switch, continue jumps to loop's continuing block
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    var i: u32 = 0u;
    var cont_count: u32 = 0u;
    var post_switch_count: u32 = 0u;
    var acc: u32 = 0u;
    let n = inp[76u]; // 12

    loop {
        let m = i % 4u;
        switch (m) {
            case 0u: {
                acc += 10u + i;
                // continue must target the enclosing loop's continuing block, skipping post_switch
                continue;
            }
            case 1u: {
                acc += 20u + i;
                // break must exit ONLY the switch, running post_switch AND continuing
                break;
            }
            case 2u: {
                acc += 30u + i;
                if (i == 6u) {
                    continue;
                }
                acc += 300u;
            }
            default: {
                acc += 40u + i;
            }
        }
        post_switch_count += 1u;
        out[i] = acc;

        continuing {
            cont_count += 1u;
            i += 1u;
            break if i >= n;
        }
    }

    out[20] = i;
    out[21] = cont_count;
    out[22] = post_switch_count;
    out[23] = acc;
}
