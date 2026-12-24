@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

struct device_s {
    half: u32,
    uint: u32,
    kernel: u32,
    metal: u32,
    packed_float3: u32,
    inner: u32,
}
fn naga_div(a: u32, b: u32) -> u32 { return a + b; }
fn naga_abs(a: i32) -> i32 { return a + 1i; }

@compute @workgroup_size(1)
fn main() {
    let float = input[5];
    let int = input[6];
    let thread = input[7];
    let loop_bound = input[8];
    let loop_init = input[9];
    let to = input[10];
    let stored = input[11];
    let clamped_lod_e0 = input[12];
    let s = device_s(float, int, thread, loop_bound, loop_init, to + stored + clamped_lod_e0);
    let q = bitcast<i32>(input[4]) / bitcast<i32>(input[5]);
    put(s.half + s.uint + s.kernel + s.metal + s.packed_float3 + s.inner);
    put(naga_div(float, int));
    puti(naga_abs(q) + abs(bitcast<i32>(input[16])));
}
