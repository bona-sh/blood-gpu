@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: u32) {
    output[next] = v;
    next++;
}

@compute @workgroup_size(1)
fn main() {
    for (var i = 32u; i < 61u; i++) {
        put(bitcast<u32>(i32(number(i))));
        put(u32(number(i)));
        put(bitcast<u32>(f32(input[i - 32u])));
        put(bitcast<u32>(f32(bitcast<i32>(input[i - 32u]))));
        put(select(0u, 1u, bool(number(i))));
    }
}
