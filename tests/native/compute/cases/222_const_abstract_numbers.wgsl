@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<private> next: u32;
fn put(v: u32) { output[next] = v; next++; }
fn puti(v: i32) { put(bitcast<u32>(v)); }
fn putf(v: f32) { put(bitcast<u32>(v)); }

const BIG1 = (1 << 40u) + (1 << 39u);
const BIG2 = BIG1 / (1 << 30u);
const BIG3 = (0x100000000 * 3) >> 10u;
const NEG_BIG = -(1 << 50u);
const NEG_DIV = NEG_BIG / (1 << 40u);
const AF1 = 1e40 * 1e-40;
const AF2 = 3.14159265358979323846;
const ALEN = length(vec2(3.0, 4.0));
const ADIST = distance(vec3(1.0, 2.0, 3.0), vec3(4.0, 6.0, 3.0));
const ANORM = normalize(vec2(3.0, 4.0));

@compute @workgroup_size(1)
fn main() {
    puti(i32(BIG2));
    put(u32(BIG3));
    puti(i32(NEG_DIV));
    putf(f32(AF1));
    putf(f32(AF2));
    putf(f32(ALEN));
    putf(f32(ADIST));
    putf(f32(ANORM.x));
    putf(f32(ANORM.y));
}
