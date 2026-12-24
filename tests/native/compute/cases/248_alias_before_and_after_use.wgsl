@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

fn use_both(a: Early, b: Late) -> u32 {
    return a[0] + b[1];
}
alias Early = array<u32, 2>;
alias Late = array<u32, 2>;

@compute @workgroup_size(1)
fn main() {
    let x = Early(input[5], input[6]);
    let y: Late = x;
    put(use_both(y, x));
}
