@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

struct PadClash {
    _pad1: u32,
    @align(16) _pad2: u32,
    v: vec3<u32>,
    _pad3: u32,
    @align(16) tail: u32,
}

@compute @workgroup_size(1)
fn main() {
    var s = PadClash(input[1], input[5], vec3<u32>(1u, 2u, 3u), input[6], input[7]);
    put(s._pad1); put(s._pad2); put(s._pad3); put(s.tail);
}
