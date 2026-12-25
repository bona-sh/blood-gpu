@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: u32) {
    output[next] = v;
    next++;
}

@compute @workgroup_size(1)
fn main() {
    let v = input[21];
    for (var i = 0u; i < 6u; i++) {
        let offset = input[64u + i] * 8u;
        for (var k = 0u; k < 5u; k++) {
            let count = input[64u + k] * 10u;
            put(extractBits(v, offset, count));
            put(bitcast<u32>(extractBits(bitcast<i32>(v), offset, count)));
            put(insertBits(v, 0x5a5a5a5au, offset, count));
        }
    }
}
