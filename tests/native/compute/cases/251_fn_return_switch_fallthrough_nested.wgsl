@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

fn sw(x: u32, y: u32) -> u32 {
    switch x {
        case 0u, 1u: {
            {
                if (y == 0u) { return 100u; } else { return 101u; }
            }
        }
        case 2u: {
            switch y {
                case 0u: { return 200u; }
                default: { return 201u; }
            }
        }
        default: { return 300u; }
    }
}

@compute @workgroup_size(1)
fn main() {
    put(sw(0u, 0u));
    put(sw(1u, 1u));
    put(sw(2u, 0u));
    put(sw(2u, 5u));
    put(sw(9u, 0u));
}
