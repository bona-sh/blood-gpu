@group(0) @binding(0) var<storage, read> _buffer_sizes: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let _mslBufferSizes = arrayLength(&_buffer_sizes);
    output[0] = _mslBufferSizes + _buffer_sizes[1];
}
