@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

fn f_cont(start: u32) -> u32 {
    var i = start;
    var acc = 0u;
    loop {
        switch i {
            case 0u: { acc += 1u; i = 1u; continue; }
            case 1u: { acc += 10u; i = 2u; continue; }
            default: { return acc + i; }
        }
    }
}

@compute @workgroup_size(1)
fn main() {
    put(f_cont(input[0]));
    put(f_cont(input[1]));
    put(f_cont(input[6]));
}
