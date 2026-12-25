@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

const U_CASES = array<u32, 6>(0u, 1u, 0x80000000u, 0xffffffffu, 0x12345678u, 0x00010000u);
const I_CASES = array<i32, 6>(0i, 1i, -1i, -2i, -2147483647 - 1, 2147483647);

@compute @workgroup_size(1)
fn main() {
    // const-eval vs runtime for u32
    put(countLeadingZeros(0u)); put(countLeadingZeros(input[0]));
    put(countLeadingZeros(0xffffffffu)); put(countLeadingZeros(input[2]));
    put(countTrailingZeros(0u)); put(countTrailingZeros(input[0]));
    put(countTrailingZeros(0x00010000u)); put(countTrailingZeros(input[31]));
    put(countOneBits(0xdeadbeefu)); put(countOneBits(input[21]));
    put(reverseBits(0x12345678u)); put(reverseBits(input[20]));
    put(firstLeadingBit(0u)); put(firstLeadingBit(input[0]));
    put(firstLeadingBit(0xffffffffu)); put(firstLeadingBit(input[2]));
    put(firstLeadingBit(0x00010000u)); put(firstLeadingBit(input[31]));
    put(firstTrailingBit(0u)); put(firstTrailingBit(input[0]));
    put(firstTrailingBit(0x00010000u)); put(firstTrailingBit(input[31]));
    // i32
    puti(firstLeadingBit(0i)); puti(firstLeadingBit(bitcast<i32>(input[0])));
    puti(firstLeadingBit(-1i)); puti(firstLeadingBit(bitcast<i32>(input[2])));
    puti(firstLeadingBit(-2i)); puti(firstLeadingBit(bitcast<i32>(input[16])));
    puti(firstLeadingBit(-2147483647 - 1)); puti(firstLeadingBit(bitcast<i32>(input[3])));
    puti(firstLeadingBit(2147483647)); puti(firstLeadingBit(bitcast<i32>(input[4])));
    puti(firstTrailingBit(0i)); puti(firstTrailingBit(bitcast<i32>(input[0])));
    puti(firstTrailingBit(-2i)); puti(firstTrailingBit(bitcast<i32>(input[16])));
    // vectors
    let cv = firstLeadingBit(vec2<u32>(0u, 0xffffffffu));
    let rv = firstLeadingBit(vec2<u32>(input[0], input[2]));
    put(cv.x); put(cv.y); put(rv.x); put(rv.y);
}
