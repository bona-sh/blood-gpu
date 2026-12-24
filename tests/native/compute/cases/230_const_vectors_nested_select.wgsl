// naga 29 panics on const select with nested vector constructors.
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }

const V_A = vec4<u32>(vec2<u32>(1u, 2u), 3u, 4u);
const V_B = vec4<u32>(5u, vec2<u32>(6u, 7u), 8u);
const V_C = vec4<bool>(vec2<bool>(true, false), true, false);
const S0 = select(V_A, V_B, true);
const S1 = select(V_A, V_B, V_C);
const S2 = select(vec4(vec2(10, 20), vec2(30, 40)), vec4(vec2(50, 60), vec2(70, 80)), false);
const SW = V_A.wzyx;
const SP = vec4<u32>(9u).xy + vec2<u32>(1u, 2u);

@compute @workgroup_size(1)
fn main() {
    put(S0.x); put(S0.y); put(S0.z); put(S0.w);
    put(S1.x); put(S1.y); put(S1.z); put(S1.w);
    puti(S2.x); puti(S2.y); puti(S2.z); puti(S2.w);
    put(SW.x); put(SW.y); put(SW.z); put(SW.w);
    put(SP.x); put(SP.y);
}
