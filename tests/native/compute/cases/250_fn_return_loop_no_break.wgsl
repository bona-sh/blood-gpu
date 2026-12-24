@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

fn f_loop(x: u32) -> u32 {
    var i = x;
    loop {
        if (i >= 5u) { return i; }
        i += 1u;
    }
}
fn f_loop_with_switch_break(x: u32) -> u32 {
    var i = x;
    loop {
        switch i {
            case 0u: { i = 2u; break; }
            case 2u: { return 42u; }
            default: { return i; }
        }
    }
}
fn f_if_loop(c: bool, x: u32) -> u32 {
    if (c) {
        loop { return x + 7u; }
    } else {
        return x + 9u;
    }
}

@compute @workgroup_size(1)
fn main() {
    put(f_loop(input[5]));
    put(f_loop_with_switch_break(input[0]));
    put(f_loop_with_switch_break(input[6]));
    put(f_if_loop(true, input[1]));
    put(f_if_loop(false, input[1]));
}
