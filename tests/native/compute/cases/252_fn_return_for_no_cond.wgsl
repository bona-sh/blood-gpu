@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

fn f_for(goal: u32) -> u32 {
    for (var i = 0u; ; i++) {
        if (i == goal) { return i * 3u; }
    }
}

@compute @workgroup_size(1)
fn main() {
    put(f_for(input[7]));
}
