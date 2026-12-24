@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: u32) {
    output[next] = v;
    next++;
}

@compute @workgroup_size(1)
fn main() {
    // min(max(e, low), high): the high bound wins.
    let low = i32(input[70]);
    let high = i32(input[67]);
    for (var i = 0u; i < 10u; i++) {
        put(bitcast<u32>(clamp(i32(input[64u + i]), low, high)));
        put(clamp(input[64u + i], input[70], input[67]));
    }
    put(bitcast<u32>(clamp(vec3(1, 5, 9), vec3(low), vec3(high)).y));
    const c = clamp(5u, 2u, 7u);
    put(c);
}
