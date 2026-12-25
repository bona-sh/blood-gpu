@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
struct Inner { inner: u32 }

@compute @workgroup_size(1)
fn main() {
    var arr = array<Inner, 2>(Inner(input[5]), Inner(input[6]));
    output[0] = arr[0].inner + arr[1].inner;
}
