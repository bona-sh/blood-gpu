@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

fn after_ret(x: u32) -> u32 {
    return x + 1u;
    var dead = x + 2u;
    dead += 1u;
}
fn loop_dead_break(x: u32) -> u32 {
    loop {
        return x + 2u;
        break;
    }
}
fn switch_dead_break(x: u32) -> u32 {
    switch x {
        case 0u: {
            return 10u;
            break;
        }
        default: {
            return 20u;
            break;
        }
    }
}

@compute @workgroup_size(1)
fn main() {
    put(after_ret(input[5]));
    put(loop_dead_break(input[6]));
    put(switch_dead_break(input[0]));
    put(switch_dead_break(input[1]));
}
