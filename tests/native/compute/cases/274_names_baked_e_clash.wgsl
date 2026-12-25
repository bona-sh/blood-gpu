@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

@compute @workgroup_size(1)
fn main() {
    let _e0 = input[1];
    let _e1 = input[5];
    let _e2 = input[6];
    let _e3 = input[7];
    let _e4 = _e0 + _e1;
    let _e5 = _e2 + _e3;
    let _e6 = _e4 * _e5;
    let _e7 = _e6 + input[8];
    let _e8 = _e7 + input[9];
    put(_e0 + _e1 + _e2 + _e3 + _e4 + _e5 + _e6 + _e7 + _e8);
}
