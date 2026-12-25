// naga 29 has no modf or frexp in constants.
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

const MA = array(modf(1.5), modf(-2.5));
const FA = array(frexp(3.0), frexp(0.5));

@compute @workgroup_size(1)
fn main() {
    putf(f32(MA[0].fract));
    putf(f32(MA[0].whole));
    putf(f32(MA[1].fract));
    putf(f32(MA[1].whole));
    putf(f32(FA[0].fract));
    puti(i32(FA[0].exp));
    putf(f32(FA[1].fract));
    puti(i32(FA[1].exp));
}
