@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

struct BS { a: bool, b: bool, v: vec2<bool> }
fn take_bool(x: bool, y: bool) -> bool { return x | y; }

@compute @workgroup_size(1)
fn main() {
    let t = input[1] != 0u;
    let f = input[0] != 0u;
    let s = BS(t & f, t | f, vec2<bool>(t & t, f | f));
    let arr = array<bool, 4>(t & f, t | f, !(t & f), take_bool(f, t));
    put(u32(s.a)); put(u32(s.b)); put(u32(s.v.x)); put(u32(s.v.y));
    for (var i = 0u; i < 4u; i++) { put(u32(arr[i])); }
    put(u32(all(vec2<bool>(t & t, t | f))));
    put(u32(any(vec2<bool>(t & f, f | f))));
}
