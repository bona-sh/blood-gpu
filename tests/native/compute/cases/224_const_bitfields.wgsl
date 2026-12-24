@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

const E0 = extractBits(0x12345678u, 0u, 0u);
const E1 = extractBits(0x12345678u, 32u, 0u);
const E2 = extractBits(0x12345678u, 0u, 32u);
const E3 = extractBits(0x12345678u, 4u, 8u);
const E4 = extractBits(0x80000000u, 31u, 1u);
const EI0 = extractBits(-1i, 0u, 0u);
const EI1 = extractBits(-1i, 32u, 0u);
const EI2 = extractBits(0x12345678i, 4u, 4u);
const EI3 = extractBits(0x12345688i, 4u, 4u);
const EI4 = extractBits(-2147483647 - 1, 31u, 1u);
const I0 = insertBits(0x12345678u, 0xffffffffu, 0u, 0u);
const I1 = insertBits(0x12345678u, 0xffffffffu, 32u, 0u);
const I2 = insertBits(0x12345678u, 0xabcdef01u, 0u, 32u);
const I3 = insertBits(0x12345678u, 0x000000aau, 8u, 8u);
const IV = insertBits(vec2<i32>(0i, -1i), vec2<i32>(5i, 2i), 4u, 4u);

@compute @workgroup_size(1)
fn main() {
    let x = input[20];
    put(E0); put(extractBits(x, input[0], input[0]));
    put(E1); put(extractBits(x, input[13], input[0]));
    put(E2); put(extractBits(x, input[0], input[13]));
    put(E3); put(extractBits(x, input[7], input[9]));
    put(E4); put(extractBits(input[3], input[12], input[1]));
    puti(EI0); puti(EI1); puti(EI2); puti(EI3); puti(EI4);
    put(I0); put(insertBits(x, input[2], input[0], input[0]));
    put(I1); put(insertBits(x, input[2], input[13], input[0]));
    put(I2); put(I3);
    puti(IV.x); puti(IV.y);
}
