@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: u32) {
    output[next] = v;
    next++;
}

@compute @workgroup_size(1)
fn main() {
    let top = bitcast<i32>(input[4]);
    let bottom = bitcast<i32>(input[3]);
    put(bitcast<u32>(top + 1));
    put(bitcast<u32>(bottom - 1));
    put(bitcast<u32>(top * top));
    put(bitcast<u32>(-bottom));
    put(bitcast<u32>(abs(bottom)));
    put(bitcast<u32>(dot(vec3(top, 2, 3), vec3(2, top, 5))));
    put(dot(vec2(input[2], 3u), vec2(input[2], input[2])));
    put(input[2] * input[2] + input[2]);
    put(bitcast<u32>(sign(bottom)));
    put(bitcast<u32>(min(bottom, top) + max(bottom, top)));
    put(bitcast<u32>(bottom / -1));
    put(bitcast<u32>(bottom % -1));
    put(bitcast<u32>(top / bitcast<i32>(input[0])));
    put(input[2] % input[0]);
}
