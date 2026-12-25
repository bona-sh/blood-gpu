@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

fn complex_ret(a: u32, b: u32) -> u32 {
    var x = a;
    var y = b;
    loop {
        switch x {
            case 0u: {
                if (y == 0u) { return 10u; }
                y -= 1u;
                x = 1u;
                break; // breaks switch, NOT loop
            }
            case 1u: {
                switch y {
                    case 0u: { return 20u; }
                    default: { x = 2u; continue; } // continues loop
                }
            }
            default: {
                return x * 100u + y;
            }
        }
    }
}

@compute @workgroup_size(1)
fn main() {
    put(complex_ret(0u, 0u));
    put(complex_ret(0u, 1u));
    put(complex_ret(0u, 3u));
    put(complex_ret(1u, 0u));
    put(complex_ret(5u, 2u));
}
