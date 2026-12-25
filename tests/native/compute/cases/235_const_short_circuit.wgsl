@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

const SC0 = false && (1 / 0 == 0);
const SC1 = true || (1 / 0 == 0);
const SC2 = (1 == 2) && (1 << 63u == 0);
const_assert !SC0 && SC1 && !SC2;

@compute @workgroup_size(1)
fn main() {
    put(u32(SC0));
    put(u32(SC1));
    put(u32(SC2));
    // runtime short-circuit with const-eval safe RHS
    let a = input[0] != 0u && (input[1] / input[0] == 1u);
    let b = input[1] != 0u || (input[1] / input[0] == 1u);
    put(u32(a));
    put(u32(b));
}
