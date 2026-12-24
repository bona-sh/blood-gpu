// endless on the reference
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }

struct Pair { a: array<u32, 2>, b: vec2<u32> }

@compute @workgroup_size(1)
fn main() {
    // A pointer whose index changes after the `let`, and a composite value.
    var slots: array<u32, 4>;
    var i = input[0];
    loop {
        let slot = &slots[i];
        let pair = Pair(array(i, i + 1u), vec2(i * 2u, 7u));
        i += 50u;
        continuing {
            *slot += pair.a[1] + pair.b.x;
            i = pair.a[0] + 1u;
            break if i == 4u;
        }
    }
    for (var k = 0u; k < 4u; k++) { put(slots[k]); }

    // One such loop in another, a `continue` after the `let`, and a value of the outer body that both use.
    var total = 0u;
    var outer = 0u;
    loop {
        let start = outer * 10u;
        outer += 100u;
        var j = 0u;
        loop {
            let now = start + j;
            j += 20u;
            if now % 2u == 0u { continue; }
            total += now;
            continuing {
                j = now - start + 1u;
                break if now >= start + 4u;
            }
        }
        put(total);
        continuing {
            outer = start / 10u + 1u;
            break if start == 20u;
        }
    }
    put(outer);

    // A condition that reads a variable before the `continuing` changes it.
    var n = 0u;
    loop {
        continuing {
            let before = n;
            n += 1u;
            break if before == 4u;
        }
    }
    put(n);
}
