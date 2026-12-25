@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

struct Leaf { x: u32, y: u32 }
alias L1 = Leaf;
alias L2 = L1;
struct Holder { a: L1, b: array<L2, 2> }
alias H1 = Holder;

fn get_y(h: H1) -> u32 { return h.a.y + h.b[1].x; }

@compute @workgroup_size(1)
fn main() {
    let l: L2 = Leaf(input[5], input[6]);
    let h: Holder = H1(l, array<L1, 2>(l, L2(input[7], input[8])));
    put(get_y(h));
}
