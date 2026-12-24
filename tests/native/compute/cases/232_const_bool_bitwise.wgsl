// naga 29 refuses const & and | on bool and vecN<bool> (WGSL 8.7).
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }

const B0: bool = true & false;
const B1: bool = true | false;
const B2: bool = true & true;
const B3: bool = false | false;
const BV0 = vec2<bool>(true, false) & vec2<bool>(true, true);
const BV1 = vec2<bool>(true, false) | vec2<bool>(false, true);

@compute @workgroup_size(1)
fn main() {
    put(u32(B0)); put(u32(B1)); put(u32(B2)); put(u32(B3));
    put(u32(BV0.x)); put(u32(BV0.y));
    put(u32(BV1.x)); put(u32(BV1.y));
}
