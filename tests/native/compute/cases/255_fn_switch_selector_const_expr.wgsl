@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

const C2 = 1 + 1;
fn sw_i(x: i32) -> i32 {
    switch x {
        default: { return -99i; }
        case -2: { return 10i; }
        case C2, 3: { return 20i; }
        case 0: { return 30i; }
    }
}
fn sw_u(x: u32) -> u32 {
    switch x {
        case 0, C2: { return 1u; }
        default: { return 2u; }
    }
}

@compute @workgroup_size(1)
fn main() {
    puti(sw_i(bitcast<i32>(input[16])));
    puti(sw_i(bitcast<i32>(input[5])));
    puti(sw_i(bitcast<i32>(input[0])));
    puti(sw_i(bitcast<i32>(input[8])));
    put(sw_u(input[0]));
    put(sw_u(input[5]));
    put(sw_u(input[6]));
}
