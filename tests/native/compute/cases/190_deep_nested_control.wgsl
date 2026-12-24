@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: u32) {
    output[next] = v;
    next++;
}

fn walk(n: u32) -> u32 {
    var sum = 0u;
    for (var a = 0u; a < 3u; a++) {
        if a == n % 3u { continue; }
        var b = 0u;
        while b < 4u {
            b++;
            switch (a + b + n) % 5u {
                case 0u: { continue; }
                case 1u, 2u: {
                    var c = 0u;
                    loop {
                        if c > b { break; }
                        switch c {
                            case 1u: { sum += 100u; }
                            default: {
                                if (c & 1u) == 0u {
                                    for (var d = 0u; d < 3u; d++) {
                                        if d == 2u && a == 1u { break; }
                                        if n > 6u && d == 1u { return sum + 100000u; }
                                        sum += d + 1u;
                                    }
                                } else {
                                    sum ^= 7u;
                                }
                            }
                        }
                        continuing {
                            c += 1u;
                            break if c == 6u;
                        }
                    }
                }
                default: { sum += 10u; break; }
            }
            sum += 1u;
        }
    }
    return sum;
}

@compute @workgroup_size(1)
fn main() {
    for (var n = 0u; n < 10u; n++) { put(walk(n)); }
}
