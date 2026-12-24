@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

alias A3 = array<u32, 3>;
alias B3 = array<u32, 3>;
alias PtrU = ptr<function, u32>;
alias PtrA = ptr<function, A3>;

fn bump(p: PtrU, a: PtrA) {
    *p += (*a)[1];
}

@compute @workgroup_size(1)
fn main() {
    var x: u32 = input[5];
    var a: A3 = B3(1u, input[6], 3u);
    bump(&x, &a);
    put(x);
}
