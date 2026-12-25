// override: T=0.25
// override: OFF=4
// override: CNT=8
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
override T: f32 = 0.5f;
override OFF: u32 = 0u;
override CNT: u32 = 4u;
override O_MIX: f32 = mix(10.0f, 20.0f, T);
override O_SM: f32 = smoothstep(0.0f, 1.0f, T);
override O_EXT: u32 = extractBits(0x12345678u, OFF, CNT);
override O_LD: f32 = ldexp(T, 4i);
override O_BC: u32 = bitcast<u32>(O_MIX);

@compute @workgroup_size(1)
fn main() {
    output[0] = bitcast<u32>(O_MIX);
    output[1] = bitcast<u32>(O_SM);
    output[2] = O_EXT;
    output[3] = bitcast<u32>(O_LD);
    output[4] = O_BC;
}
