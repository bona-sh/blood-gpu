@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

const S0: i32 = (-1i) << 31u;
const S1: i32 = (-2i) << 30u;
const S2: i32 = 1i << 30u;
const S3: i32 = (-1i) >> 31u;
const S4: i32 = (-2147483647 - 1) >> 31u;
const S5: u32 = 1u << 31u;
const S6: u32 = 0xffffffffu >> 31u;
const S7: u32 = 0u << 31u;
const S8 = (1 << 62u) >> 40u;
const S9 = ((-1) << 63u) >> 63u;
const S10 = ((-2) << 62u) >> 60u;
const SV = vec2<i32>(-1i, 1i) << vec2<u32>(31u, 30u);
const SV2 = vec2<u32>(1u, 0x80000000u) >> vec2<u32>(0u, 31u);

@compute @workgroup_size(1)
fn main() {
    puti(S0); puti(S1); puti(S2); puti(S3); puti(S4);
    put(S5); put(S6); put(S7);
    puti(i32(S8)); puti(i32(S9)); puti(i32(S10));
    puti(SV.x); puti(SV.y);
    put(SV2.x); put(SV2.y);
}
